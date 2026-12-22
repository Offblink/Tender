import QtQuick
import QtQuick.Window
import Tender

// Tender conflict window for same-name copy/move/rename conflicts.
// Independent top-level window (drag anywhere on the card), never modal, so
// the file window stays usable while it is open.
// Options come from Transfer.conflictInfo:
//   copy/move: replace | keepBoth | skip | allKeepBoth
//   rename:    replace | cancel
Window {
    id: win
    objectName: "transferConflictWindow"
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
    signal chosen(string policy)

    readonly property bool renameConflict: info && info.type === "renameConflict"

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

    function labelFor(policy) {
        switch (policy) {
        case "replace": return "替换"
        case "keepBoth": return "保留两者"
        case "skip": return "跳过"
        case "allKeepBoth": return "全部应用"
        case "cancel": return "取消"
        default: return policy
        }
    }

    onClosing: function(close) {
        close.accepted = false
        win.chosen(win.renameConflict ? "cancel" : "skip")
    }

    Shortcut {
        sequence: "Esc"
        enabled: win.open
        onActivated: win.chosen(win.renameConflict ? "cancel" : "skip")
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

        // Drag anywhere on the card (buttons on top still receive clicks).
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
                text: win.renameConflict ? "名称已存在" : "目标位置已有同名项目"
                wrapMode: Text.Wrap
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.subtitle.size
                font.weight: Expressive.type.subtitle.weight
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
                text: (win.info && win.info.sourceName ? win.info.sourceName : "")
                    + "  →  " + (win.info && win.info.targetName ? win.info.targetName : "")
            }

            Text {
                width: parent.width
                elide: Text.ElideMiddle
                text: win.info && win.info.targetPath ? win.info.targetPath : ""
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Text {
                visible: !win.renameConflict
                width: parent.width
                wrapMode: Text.Wrap
                text: win.renameConflict
                    ? ""
                    : "「替换」覆盖目标文件；「保留两者」自动创建 name (2)；「全部应用」将对本次剩余同名冲突均保留两者。"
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
                            buttonRole: modelData === "replace" ? 1 : 2
                            onClicked: win.chosen(modelData)
                        }
                    }
                }
            }
        }
    }
}
