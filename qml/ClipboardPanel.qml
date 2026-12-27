import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "clipboardWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 420
    height: 540

    property real reveal: 0
    property int currentIndex: 0
    readonly property int itemCount: Clipboard.count

    function playOpen(reset) {
        if (App.reducedMotion) {
            openAnim.stop()
            closeAnim.stop()
            reveal = 1
            return
        }
        if (reset)
            reveal = 0
        closeAnim.stop()
        openAnim.restart()
    }

    function fadeOut() {
        if (App.reducedMotion) {
            openAnim.stop()
            closeAnim.stop()
            App.finishHideClipboardPanel()
            return
        }
        openAnim.stop()
        closeAnim.restart()
    }

    NumberAnimation {
        id: openAnim
        target: win
        property: "reveal"
        to: 1
        duration: 200
        easing.type: Easing.BezierSpline
        easing.bezierCurve: [0.1, 0.9, 0.2, 1.0]
    }

    NumberAnimation {
        id: closeAnim
        target: win
        property: "reveal"
        to: 0
        duration: 150
        easing.type: Easing.BezierSpline
        easing.bezierCurve: [0.4, 0.0, 1.0, 1.0]
        onFinished: App.finishHideClipboardPanel()
    }

    onVisibleChanged: {
        if (visible) {
            currentIndex = 0
            focusScope.forceActiveFocus()
            playOpen(true)
        } else {
            openAnim.stop()
            closeAnim.stop()
            reveal = 0
        }
    }

    onActiveChanged: {
        if (active)
            focusScope.forceActiveFocus()
    }

    Item {
        id: focusScope
        anchors.fill: parent
        focus: true
        opacity: win.reveal
        transform: Translate { y: (1 - win.reveal) * 14 }

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape) {
                App.closeClipboardPanel()
                event.accepted = true
            } else if (event.key === Qt.Key_Down) {
                if (win.itemCount > 0)
                    win.currentIndex = Math.min(win.itemCount - 1, win.currentIndex + 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Up) {
                if (win.itemCount > 0)
                    win.currentIndex = Math.max(0, win.currentIndex - 1)
                event.accepted = true
            } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                var items = Clipboard.items
                if (win.currentIndex >= 0 && win.currentIndex < items.length)
                    App.pasteClipboardItem(items[win.currentIndex].id)
                event.accepted = true
            } else if (event.key === Qt.Key_Delete) {
                var list = Clipboard.items
                if (win.currentIndex >= 0 && win.currentIndex < list.length) {
                    Clipboard.removeItem(list[win.currentIndex].id)
                    if (win.currentIndex >= Clipboard.count)
                        win.currentIndex = Math.max(0, Clipboard.count - 1)
                }
                event.accepted = true
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder
            clip: true

            Item {
                id: header
                x: 20
                y: 12
                width: parent.width - 40
                height: 40

                Text {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: "剪贴板历史"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: Expressive.type.titleMedium.weight
                }

                Rectangle {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    width: clearLabel.implicitWidth + 24
                    height: 30
                    radius: Expressive.shapeFull
                    enabled: Clipboard.count > 0
                    opacity: enabled ? 1 : 0.4
                    color: clearMouse.containsMouse ? Expressive.withAlpha(Expressive.error, 0.18) : "transparent"

                    Text {
                        id: clearLabel
                        anchors.centerIn: parent
                        text: "清空全部"
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                        font.weight: 500
                    }

                    MouseArea {
                        id: clearMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        enabled: parent.enabled
                        cursorShape: Qt.PointingHandCursor
                        onClicked: Clipboard.clearAll()
                    }
                }
            }

            ListView {
                id: list
                x: 12
                y: header.y + header.height + 4
                width: parent.width - 24
                height: parent.height - y - 44
                clip: true
                spacing: 8
                model: Clipboard.items
                boundsBehavior: Flickable.StopAtBounds

                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool isCurrent: index === win.currentIndex
                    readonly property bool hovered: rowMouse.containsMouse
                    readonly property var files: modelData.files || []

                    width: list.width
                    height: rowBody.height + 20
                    radius: Expressive.shapeLgInc
                    color: isCurrent
                        ? Expressive.withAlpha(App.accentColor, 0.20)
                        : (hovered
                           ? Expressive.withAlpha(App.accentColor, 0.10)
                           : Expressive.surfaceContainerLow)
                    border.width: isCurrent ? 1.5 : (hovered ? 1 : 0)
                    border.color: isCurrent
                        ? Expressive.withAlpha(App.accentColor, 0.70)
                        : Expressive.withAlpha(App.accentColor, 0.35)

                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            win.currentIndex = index
                            App.pasteClipboardItem(row.modelData.id)
                        }
                        onEntered: win.currentIndex = index
                    }

                    Item {
                        id: rowBody
                        x: 12
                        y: 10
                        width: parent.width - 24 - 30
                        height: contentColumn.implicitHeight

                        Column {
                            id: contentColumn
                            width: parent.width
                            spacing: 6

                            // Text entry: preview up to 4 lines.
                            Text {
                                visible: row.modelData.kind === "text"
                                width: contentColumn.width
                                text: row.modelData.preview || ""
                                color: Expressive.content
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                                wrapMode: Text.Wrap
                                maximumLineCount: 4
                                elide: Text.ElideRight
                            }

                            // Image entry: thumbnail.
                            Row {
                                visible: row.modelData.kind === "image"
                                spacing: 10
                                width: contentColumn.width

                                Rectangle {
                                    width: 64
                                    height: 64
                                    radius: Expressive.shapeMd
                                    color: Expressive.surfaceContainerHigh
                                    clip: true

                                    Image {
                                        anchors.fill: parent
                                        source: row.modelData.imageKey
                                            ? "image://icon/" + row.modelData.imageKey : ""
                                        fillMode: Image.PreserveAspectCrop
                                        sourceSize.width: 160
                                        sourceSize.height: 160
                                        asynchronous: true
                                    }
                                }

                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 2
                                    Text {
                                        text: "图片"
                                        color: Expressive.content
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                        font.weight: 500
                                    }
                                    Text {
                                        text: row.modelData.width + " × " + row.modelData.height
                                        color: Expressive.contentVariant
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.caption.size
                                    }
                                }
                            }

                            // File list entry: path + icon (image files use a thumbnail).
                            Column {
                                visible: row.modelData.kind === "files"
                                spacing: 6
                                width: contentColumn.width

                                Repeater {
                                    model: row.files.slice(0, 3)
                                    delegate: Row {
                                        id: fileRow
                                        required property var modelData
                                        spacing: 8
                                        width: contentColumn.width - 8

                                        Item {
                                            width: 28
                                            height: 28

                                            Rectangle {
                                                anchors.fill: parent
                                                radius: Expressive.shapeSm
                                                color: Expressive.surfaceContainerHigh
                                                clip: true

                                                Image {
                                                    id: fileIconImg
                                                    anchors.fill: parent
                                                    visible: !!fileRow.modelData.iconKey
                                                        && fileRow.modelData.iconKey.length > 0
                                                        && status !== Image.Error
                                                    source: fileRow.modelData.iconKey
                                                        ? "image://icon/" + fileRow.modelData.iconKey : ""
                                                    fillMode: Image.PreserveAspectFit
                                                    sourceSize.width: 82
                                                    sourceSize.height: 82
                                                    asynchronous: true
                                                }

                                                FileGlyph {
                                                    visible: !fileIconImg.visible
                                                    anchors.centerIn: parent
                                                    width: 20
                                                    height: 20
                                                    kind: fileRow.modelData.glyph || "file"
                                                }
                                            }

                                            // Shortcut badge (bottom-left), matching FileCard.
                                            Rectangle {
                                                visible: fileRow.modelData.isLnk === true
                                                x: -3
                                                y: 14
                                                width: 15
                                                height: 15
                                                radius: 7.5
                                                color: Expressive.withAlpha(Expressive.surfaceContainerHighest, 0.94)
                                                border.width: 1
                                                border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.8)

                                                Text {
                                                    anchors.centerIn: parent
                                                    text: "↗"
                                                    color: Expressive.content
                                                    font.family: Expressive.fontFamily
                                                    font.pixelSize: 9
                                                    font.weight: 700
                                                }
                                            }
                                        }

                                        Text {
                                            width: fileRow.width - 36
                                            anchors.verticalCenter: parent.verticalCenter
                                            text: fileRow.modelData.path
                                            elide: Text.ElideMiddle
                                            color: Expressive.content
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: Expressive.type.caption.size
                                        }
                                    }
                                }

                                Text {
                                    visible: row.files.length > 3
                                    text: "还有 " + (row.files.length - 3) + " 个文件"
                                    color: Expressive.contentVariant
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.caption.size
                                }
                            }
                        }
                    }

                    // Remove one entry.
                    Rectangle {
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.top: parent.top
                        anchors.topMargin: 6
                        width: 26
                        height: 26
                        radius: Expressive.shapeFull
                        color: removeMouse.containsMouse
                            ? Expressive.withAlpha(Expressive.content, 0.12) : "transparent"

                        Text {
                            anchors.centerIn: parent
                            text: "\u2715"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 12
                        }

                        MouseArea {
                            id: removeMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Clipboard.removeItem(row.modelData.id)
                        }
                    }
                }
            }

            ScrollBar {
                x: list.x + list.width - 8
                y: list.y
                width: 10
                height: list.height
                target: list
            }

            // Empty state.
            Column {
                visible: Clipboard.count === 0
                anchors.centerIn: parent
                anchors.verticalCenterOffset: 8
                spacing: 8

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "暂无剪贴板记录"
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: 500
                }

                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "复制文本、图片或文件后会出现在这里"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            // Footer hints.
            Item {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 40

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    text: "↑↓ 选择 · Enter 粘贴 · Del 删除 · Esc 关闭"
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    text: Clipboard.count + " / " + 40
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }
        }
    }
}
