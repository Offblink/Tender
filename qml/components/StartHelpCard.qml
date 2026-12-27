import QtQuick
import Tender

Rectangle {
    id: helpCard
    property Item dragRoot: null
    property var host: null
    readonly property bool hovered: helpCardMouse.containsMouse
        && dragRoot.dragId === ""
    readonly property real naturalWidth: Math.max(252, Math.min(320,
        Math.max(helpTitle.implicitWidth, helpSubtitle.implicitWidth,
                 helpFlow.implicitWidth,
                 helpFooter.implicitWidth) + 40))
    x: dragRoot.dragId === "help"
        ? dragRoot.dragX("help")
        : dragRoot.visualSlotX("help")
    y: dragRoot.dragId === "help"
        ? dragRoot.dragY("help")
        : dragRoot.visualSlotY("help")
    width: dragRoot.fittedWidth("help")
    visible: width >= 200
    height: Expressive.grid.tileLarge
    z: dragRoot.dragId === "help" ? 20 : (hovered ? 5 : 0)
    radius: Expressive.shapeXl
    color: Expressive.primaryContainer
    clip: true
    scale: hovered ? 1.014 : 1.0

    Behavior on scale {
        enabled: !App.reducedMotion
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    transform: Translate {
        y: helpCard.hovered ? -2 : 0
        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
    }

    Behavior on x {
        enabled: dragRoot.dragId !== "help" && (dragRoot.shiftAnim || dragRoot.settleId === "help")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    Behavior on y {
        enabled: dragRoot.dragId !== "help" && (dragRoot.shiftAnim || dragRoot.settleId === "help")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    MouseArea {
        id: helpCardMouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        property bool dragged: false

        onPressed: (mouse) => {
            dragged = false
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.beginDrag("help", p)
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.updateDrag("help", p)
            if (dragRoot.didDrag)
                dragged = true
        }
        onReleased: (mouse) => {
            if (dragRoot.didDrag)
                dragged = true
            dragRoot.endDrag("help")
            if (!dragged) {
                var origin = helpCard.mapToItem(host.contentItem, 0, 0)
                App.openPageFromCover("help", host.x + origin.x, host.y + origin.y,
                                      helpCard.width, helpCard.height,
                                      helpCard.radius, helpCard.color, "上手指南")
            }
            dragged = false
        }
        onCanceled: {
            dragRoot.endDrag("help")
            dragged = false
        }
    }

    CardHoverTint { hovered: helpCard.hovered }

    Item {
        anchors.fill: parent
        anchors.margins: 20

        Text {
            id: helpTitle
            text: "帮助"
            color: Expressive.contentPrimaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: Expressive.type.titleMedium.weight
        }

        TenderGlyph {
            id: helpCardIcon
            anchors.right: parent.right
            anchors.top: parent.top
            width: 19
            height: 19
            kind: "help"
            color: Expressive.contentPrimaryContainer
            accentColor: Expressive.contentPrimaryContainer
            hovered: helpCardMouse.containsMouse
            opacity: helpCard.hovered ? 1.0 : 0.72
            scale: helpCard.hovered ? 1.12 : 1.0
            Behavior on opacity {
                NumberAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
            Behavior on scale {
                enabled: !App.reducedMotion
                NumberAnimation { duration: 180; easing.type: Easing.OutBack; easing.overshoot: 1.12 }
            }
        }

        Text {
            id: helpSubtitle
            anchors.top: helpTitle.bottom
            anchors.topMargin: 2
            text: "上手指南 · 常用快捷键"
            color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.80)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
        }

        Flow {
            id: helpFlow
            anchors.top: helpSubtitle.bottom
            anchors.topMargin: 14
            width: parent.width
            spacing: 6

            Repeater {
                model: [
                    { key: "Win", label: "开始屏幕" },
                    { key: "Win+C", label: "动作条" },
                    { key: "Win+R", label: "运行" },
                    { key: "Win+S", label: "设置" }
                ]
                delegate: Rectangle {
                    width: chipRow.implicitWidth + 16
                    height: 28
                    radius: Expressive.shapeFull
                    color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.10)

                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 5
                        Text {
                            text: modelData.key
                            color: Expressive.contentPrimaryContainer
                            font.family: "Consolas"
                            font.pixelSize: 11
                            font.weight: 600
                        }
                        Text {
                            text: modelData.label
                            color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.78)
                            font.family: Expressive.fontFamily
                            font.pixelSize: 11
                        }
                    }
                }
            }
        }

        Text {
            id: helpFooter
            anchors.bottom: parent.bottom
            text: "打开上手指南"
            color: Expressive.withAlpha(Expressive.contentPrimaryContainer, 0.75)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }
    }
}
