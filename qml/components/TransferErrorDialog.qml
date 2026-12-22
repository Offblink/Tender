import QtQuick
import QtQuick.Window
import Tender

// Tender error window for transfer failures (copy busy/permission, disk full,
// invalid name, network errors…). Independent top-level window (drag anywhere
// on the card), never modal; never shows Shell error dialogs.
Window {
    id: win
    objectName: "transferErrorWindow"
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 560
    height: card.height + 24

    property var info: ({})
    property bool open: false
    property bool shown: false
    property bool hasSavedPos: false
    property real savedX: 0
    property real savedY: 0
    signal chosen(string choice)

    onXChanged: {
        if (win.shown) {
            win.savedX = win.x
            win.hasSavedPos = true
        }
    }
    onYChanged: {
        if (win.shown) {
            win.savedY = win.y
            win.hasSavedPos = true
        }
    }

    onOpenChanged: {
        if (open) {
            hideTimer.stop()
            var minX = Screen.virtualX
            var minY = Screen.virtualY
            var maxX = minX + Math.max(0, Screen.desktopAvailableWidth - win.width)
            var maxY = minY + Math.max(0, Screen.desktopAvailableHeight - win.height)
            var px = Math.round(minX + (Screen.desktopAvailableWidth - win.width) / 2)
            var py = Math.round(minY + (Screen.desktopAvailableHeight - win.height) / 2)
            if (win.hasSavedPos) {
                px = Math.min(Math.max(Math.round(win.savedX), minX), maxX)
                py = Math.min(Math.max(Math.round(win.savedY), minY), maxY)
            }
            win.x = px
            win.y = py
            win.show()
            win.raise()
            win.requestActivate()
            win.shown = true
        } else {
            win.shown = false
            if (win.visible)
                hideTimer.restart()
        }
    }

    Timer {
        id: hideTimer
        interval: App.reducedMotion ? 1 : 180
        onTriggered: {
            if (!win.open)
                win.hide()
        }
    }

    function labelFor(choice) {
        switch (choice) {
        case "retry": return "重试"
        case "skip": return "跳过"
        case "skipAll": return "全部跳过"
        case "cancel": return "取消"
        default: return choice
        }
    }

    onClosing: function(close) {
        close.accepted = false
        win.chosen("cancel")
    }

    Shortcut {
        sequence: "Esc"
        enabled: win.open
        onActivated: win.chosen("cancel")
    }

    Rectangle {
        id: card
        width: 500
        height: column.implicitHeight + 48
        anchors.horizontalCenter: parent.horizontalCenter
        y: 12
        radius: Expressive.shapeXl
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
        opacity: win.shown ? 1 : 0
        scale: win.shown ? 1 : 0.96
        transformOrigin: Item.Center

        Behavior on opacity {
            enabled: !App.reducedMotion
            NumberAnimation {
                duration: 150
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Expressive.curveMain
            }
        }
        Behavior on scale {
            enabled: !App.reducedMotion
            NumberAnimation {
                duration: 160
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Expressive.curveMain
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton
            onPressed: (mouse) => {
                if (mouse.button === Qt.LeftButton)
                    win.startSystemMove()
            }
        }

        Column {
            id: column
            x: 24
            y: 24
            width: card.width - 48
            spacing: 10

            Text {
                width: parent.width
                text: "操作失败"
                wrapMode: Text.Wrap
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.subtitle.size
                font.weight: Expressive.type.subtitle.weight
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: win.info && win.info.message ? win.info.message : "未知错误"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                width: parent.width
                elide: Text.ElideMiddle
                visible: !!(win.info && win.info.path)
                text: win.info && win.info.path ? win.info.path : ""
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "「取消」将停止当前任务；源文件不会被删除，已复制的半成品会被清理。"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Item {
                width: parent.width
                height: 44

                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Repeater {
                        model: win.info && win.info.options ? win.info.options : []

                        delegate: Button {
                            required property var modelData
                            text: win.labelFor(modelData)
                            buttonRole: modelData === "retry" ? 1 : 2
                            onClicked: win.chosen(modelData)
                        }
                    }
                }
            }
        }
    }
}
