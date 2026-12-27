import QtQuick
import Tender

Rectangle {
    id: usageCard
    property Item dragRoot: null
    property var host: null
    readonly property bool hovered: usageCardMouse.containsMouse
        && dragRoot.dragId === ""
    readonly property real naturalWidth: Math.max(252, Math.min(320,
        Math.max(usageTitle.implicitWidth, usageSubtitle.implicitWidth,
                 usageTotal.implicitWidth + 16 + usageBadge.implicitWidth,
                 usageCurrent.implicitWidth,
                 usageFooter.implicitWidth) + 40))
    x: dragRoot.dragId === "usage"
        ? dragRoot.dragX("usage")
        : dragRoot.visualSlotX("usage")
    y: dragRoot.dragId === "usage"
        ? dragRoot.dragY("usage")
        : dragRoot.visualSlotY("usage")
    width: dragRoot.fittedWidth("usage")
    visible: width >= 200
    height: Expressive.grid.tileLarge
    z: dragRoot.dragId === "usage" ? 20 : (hovered ? 5 : 0)
    radius: Expressive.shapeXl
    color: Expressive.surfaceContainerHigh
    clip: true
    scale: hovered ? 1.014 : 1.0

    Behavior on scale {
        enabled: !App.reducedMotion
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    transform: Translate {
        y: usageCard.hovered ? -2 : 0
        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
    }

    Behavior on x {
        enabled: dragRoot.dragId !== "usage" && (dragRoot.shiftAnim || dragRoot.settleId === "usage")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    Behavior on y {
        enabled: dragRoot.dragId !== "usage" && (dragRoot.shiftAnim || dragRoot.settleId === "usage")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    MouseArea {
        id: usageCardMouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        property bool dragged: false

        onPressed: (mouse) => {
            dragged = false
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.beginDrag("usage", p)
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.updateDrag("usage", p)
            if (dragRoot.didDrag)
                dragged = true
        }
        onReleased: (mouse) => {
            if (dragRoot.didDrag)
                dragged = true
            dragRoot.endDrag("usage")
            if (!dragged) {
                var origin = usageCard.mapToItem(host.contentItem, 0, 0)
                App.openPageFromCover("usage", host.x + origin.x, host.y + origin.y,
                                      usageCard.width, usageCard.height,
                                      usageCard.radius, usageCard.color, "凤辣子")
            }
            dragged = false
        }
        onCanceled: {
            dragRoot.endDrag("usage")
            dragged = false
        }
    }

    CardHoverTint { hovered: usageCard.hovered }

    Item {
        anchors.fill: parent
        anchors.margins: 20

        Text {
            id: usageTitle
            text: "凤辣子"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: Expressive.type.titleMedium.weight
        }

        Text {
            id: usageCardIcon
            anchors.right: parent.right
            anchors.top: parent.top
            text: "\uE916"
            color: Expressive.withAlpha(Expressive.content, usageCard.hovered ? 1.0 : 0.7)
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 13
            Behavior on color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
        }

        SequentialAnimation {
            id: usageIconPulse
            NumberAnimation {
                target: usageCardIcon; property: "scale"
                from: 1; to: 1.32; duration: 130; easing.type: Easing.OutCubic
            }
            NumberAnimation {
                target: usageCardIcon; property: "scale"
                from: 1.32; to: 1; duration: 240
                easing.type: Easing.OutBack; easing.overshoot: 1.6
            }
        }

        Connections {
            target: usageCardMouse
            function onContainsMouseChanged() {
                if (usageCardMouse.containsMouse && !App.reducedMotion
                        && dragRoot.dragId === "")
                    usageIconPulse.restart()
            }
        }

        Text {
            id: usageSubtitle
            anchors.top: usageTitle.bottom
            anchors.topMargin: 2
            text: Usage.enabled ? "使用时长 · 今日" : "使用时长 · 已关闭"
            color: Expressive.withAlpha(Expressive.content, 0.78)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
        }

        Text {
            id: usageTotal
            anchors.top: usageTitle.bottom
            anchors.topMargin: 26
            width: parent.width
            text: Usage.enabled ? Usage.todayText : "—"
            elide: Text.ElideRight
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 30
            font.weight: 500
        }

        Text {
            id: usageBadge
            anchors.right: parent.right
            anchors.top: usageTitle.bottom
            anchors.topMargin: 42
            text: Usage.statusText
            color: Expressive.withAlpha(Expressive.content, 0.78)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
        }

        Text {
            id: usageCurrent
            anchors.top: usageTotal.bottom
            anchors.topMargin: 2
            width: parent.width
            elide: Text.ElideRight
            text: {
                if (!Usage.enabled)
                    return "点击统计页开启"
                if (Usage.currentApp.length > 0)
                    return "当前：" + Usage.currentApp
                return "当前：无前台应用"
            }
            color: Expressive.withAlpha(Expressive.content, 0.72)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }

        Text {
            id: usageFooter
            anchors.bottom: parent.bottom
            text: "查看统计"
            color: Expressive.withAlpha(Expressive.content, 0.72)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }
    }
}
