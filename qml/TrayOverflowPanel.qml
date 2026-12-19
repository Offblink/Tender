import QtQuick
import QtQuick.Window
import Tender

// M-T2/M-T3 self-drawn tray overflow panel (Route A): third-party tray items
// read through UI Automation, rendered in Tender's M3 language. Left click
// invokes via UIA; right click opens the native icon menu; every failure path
// falls back to the native overflow island.
Window {
    id: win
    objectName: "trayOverflowWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 288
    height: 300

    readonly property var items: App.trayOverflowItems
    readonly property bool closing: App.trayOverflowClosing
    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    property real reveal: 0
    property real contentOpacity: 0
    property real contentLift: 10

    function playOpen(reset) {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            reveal = 1
            contentOpacity = 1
            contentLift = 0
            return
        }
        if (reset) {
            reveal = 0
            contentOpacity = 0
            contentLift = 10
        }
        closeGroup.stop()
        openReveal.to = 1
        openOpacity.to = 1
        openLift.to = 0
        openGroup.restart()
    }

    function playClose() {
        if (App.reducedMotion) {
            openGroup.stop()
            closeGroup.stop()
            reveal = 0
            contentOpacity = 0
            contentLift = 10
            App.finishTrayOverflowClose()
            return
        }
        openGroup.stop()
        closeReveal.to = 0
        closeOpacity.to = 0
        closeGroup.restart()
    }

    ParallelAnimation {
        id: openGroup
        NumberAnimation {
            id: openReveal
            target: win
            property: "reveal"
            to: 1
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: openOpacity
            target: win
            property: "contentOpacity"
            to: 1
            duration: 130
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: openLift
            target: win
            property: "contentLift"
            to: 0
            duration: 150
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
            duration: 120
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: closeOpacity
            target: win
            property: "contentOpacity"
            to: 0
            duration: 90
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (win.closing)
            App.finishTrayOverflowClose()
    }

    Connections {
        target: App
        function onTrayOverflowClosingChanged() {
            if (App.trayOverflowClosing)
                win.playClose()
        }
        function onTrayOverflowChanged() {
            if (win.visible && !App.trayOverflowClosing && win.reveal >= 1
                    && !openGroup.running)
                win.playOpen(false)
        }
    }

    onActiveChanged: {
        if (!active && visible)
            App.closeTrayOverflow()
    }

    onVisibleChanged: {
        if (visible) {
            root.forceActiveFocus()
            playOpen(true)
        } else {
            openGroup.stop()
            closeGroup.stop()
            reveal = 0
            contentOpacity = 0
            contentLift = 10
        }
    }

    Shortcut {
        sequence: "Esc"
        enabled: win.visible
        onActivated: App.closeTrayOverflow()
    }

    Item {
        id: root
        anchors.fill: parent
        opacity: win.contentOpacity
        transform: Translate { y: win.contentLift }

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
        }

        Text {
            id: header
            anchors.left: parent.left
            anchors.leftMargin: 16
            anchors.top: parent.top
            anchors.topMargin: 12
            height: 22
            text: "托盘图标"
            verticalAlignment: Text.AlignVCenter
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 12
            font.weight: 600
        }

        Flickable {
            id: flick
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: header.bottom
            anchors.topMargin: 4
            anchors.bottom: nativeButton.top
            anchors.bottomMargin: 4
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            clip: true
            contentWidth: width
            contentHeight: itemsColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: itemsColumn
                width: flick.width
                spacing: 2

                Repeater {
                    model: win.items
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        required property int index
                        width: itemsColumn.width
                        height: 44
                        radius: Expressive.shapeSm
                        color: rowMouse.containsMouse || rowHover.hovered
                            ? Expressive.withAlpha(App.accentColor, 0.16)
                            : "transparent"

                        HoverHandler { id: rowHover }

                        Behavior on color {
                            ColorAnimation {
                                duration: App.reducedMotion ? 1
                                    : Expressive.motionExpressiveFastEffects
                            }
                        }

                        Rectangle {
                            id: glyphDot
                            anchors.left: parent.left
                            anchors.leftMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            width: 28
                            height: 28
                            radius: Expressive.shapeFull
                            color: Expressive.withAlpha(App.accentColor, 0.22)
                            Text {
                                anchors.centerIn: parent
                                text: {
                                    var label = row.modelData && row.modelData.label
                                        ? String(row.modelData.label) : ""
                                    return label.length > 0
                                        ? label.charAt(0).toUpperCase() : "?"
                                }
                                color: App.accentColor
                                font.family: Expressive.fontFamily
                                font.pixelSize: 13
                                font.weight: 700
                            }
                        }

                        Text {
                            anchors.left: glyphDot.right
                            anchors.leftMargin: 10
                            anchors.right: parent.right
                            anchors.rightMargin: 12
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.modelData && row.modelData.label
                                ? row.modelData.label : ""
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }

                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: (event) => {
                                if (!row.modelData || !row.modelData.name)
                                    return
                                if (event.button === Qt.RightButton)
                                    App.contextTrayOverflowItem(row.modelData.name)
                                else
                                    App.activateTrayOverflowItem(row.modelData.name)
                            }
                        }
                    }
                }
            }
        }

        ScrollBar {
            anchors.right: parent.right
            anchors.rightMargin: 4
            anchors.top: flick.top
            anchors.bottom: flick.bottom
            target: flick
            active: flick.contentHeight > flick.height + 0.5
        }

        Rectangle {
            id: nativeButton
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            anchors.bottomMargin: 8
            height: 38
            radius: Expressive.shapeSm
            color: nativeMouse.containsMouse
                ? Expressive.withAlpha(Expressive.content, 0.08)
                : "transparent"

            Behavior on color {
                ColorAnimation {
                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                }
            }

            Text {
                anchors.centerIn: parent
                text: "更多选项（原生托盘）"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            MouseArea {
                id: nativeMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: App.openNativeTrayOverflow()
            }
        }
    }
}
