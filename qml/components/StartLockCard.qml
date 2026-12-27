import QtQuick
import Tender

Rectangle {
    id: lockCard
    property Item dragRoot: null
    property var host: null
    readonly property bool hovered: lockCardMouse.containsMouse
        && dragRoot.dragId === ""
    readonly property real naturalWidth: Math.max(240,
        Math.max(lockTitle.implicitWidth, lockSubtitle.implicitWidth,
                 lockCount.implicitWidth + 16 + lockBadge.implicitWidth,
                 lockFooter.implicitWidth,
                 lockHint.implicitWidth) + 40)
    x: dragRoot.dragId === "lock"
        ? dragRoot.dragX("lock")
        : dragRoot.visualSlotX("lock")
    y: dragRoot.dragId === "lock"
        ? dragRoot.dragY("lock")
        : dragRoot.visualSlotY("lock")
    width: dragRoot.fittedWidth("lock")
    visible: width >= 200
    height: Expressive.grid.tileLarge
    z: dragRoot.dragId === "lock" ? 20 : (hovered ? 5 : 0)
    radius: Expressive.shapeXl
    color: Expressive.tertiaryContainer
    clip: true
    scale: hovered ? 1.014 : 1.0

    Behavior on scale {
        enabled: !App.reducedMotion
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    transform: Translate {
        y: lockCard.hovered ? -2 : 0
        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
    }

    Behavior on x {
        enabled: dragRoot.dragId !== "lock" && (dragRoot.shiftAnim || dragRoot.settleId === "lock")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    Behavior on y {
        enabled: dragRoot.dragId !== "lock" && (dragRoot.shiftAnim || dragRoot.settleId === "lock")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    MouseArea {
        id: lockCardMouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        property bool dragged: false

        onPressed: (mouse) => {
            dragged = false
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.beginDrag("lock", p)
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.updateDrag("lock", p)
            if (dragRoot.didDrag)
                dragged = true
        }
        onReleased: (mouse) => {
            if (dragRoot.didDrag)
                dragged = true
            dragRoot.endDrag("lock")
            if (!dragged) {
                var origin = lockCard.mapToItem(host.contentItem, 0, 0)
                App.openPageFromCover("lock", host.x + origin.x, host.y + origin.y,
                                      lockCard.width, lockCard.height,
                                      lockCard.radius, lockCard.color, "铜雀")
            }
            dragged = false
        }
        onCanceled: {
            dragRoot.endDrag("lock")
            dragged = false
        }
    }

    CardHoverTint { hovered: lockCard.hovered }

    Item {
        anchors.fill: parent
        anchors.margins: 20

        Text {
            id: lockTitle
            text: "铜雀"
            color: Expressive.contentTertiaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: Expressive.type.titleMedium.weight
        }

        Text {
            id: lockCardIcon
            anchors.right: parent.right
            anchors.top: parent.top
            text: "\uE72E"
            color: Expressive.contentTertiaryContainer
            opacity: lockCard.hovered ? 1.0 : 0.7
            scale: lockCard.hovered ? 1.12 : 1.0
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 13
            Behavior on opacity {
                NumberAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
            Behavior on scale {
                enabled: !App.reducedMotion
                NumberAnimation { duration: 180; easing.type: Easing.OutBack; easing.overshoot: 1.12 }
            }
        }

        SequentialAnimation {
            id: lockIconShake
            NumberAnimation { target: lockCardIcon; property: "rotation"; from: 0; to: -12; duration: 70 }
            NumberAnimation { target: lockCardIcon; property: "rotation"; from: -12; to: 12; duration: 110 }
            NumberAnimation { target: lockCardIcon; property: "rotation"; from: 12; to: -6; duration: 90 }
            NumberAnimation { target: lockCardIcon; property: "rotation"; from: -6; to: 0; duration: 90 }
        }

        Connections {
            target: lockCardMouse
            function onContainsMouseChanged() {
                if (lockCardMouse.containsMouse && !App.reducedMotion
                        && dragRoot.dragId === "")
                    lockIconShake.restart()
            }
        }

        Text {
            id: lockSubtitle
            anchors.top: lockTitle.bottom
            anchors.topMargin: 2
            text: "应用锁 · " + Lock.statusText
            color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.78)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
        }

        Text {
            id: lockCount
            anchors.top: lockTitle.bottom
            anchors.topMargin: 26
            text: !Lock.configured ? "未设置" : (Lock.enabledRuleCount + " 条规则")
            color: Expressive.contentTertiaryContainer
            font.family: Expressive.fontFamily
            font.pixelSize: 34
            font.weight: 500
        }

        Text {
            id: lockBadge
            visible: Lock.configured
            anchors.right: parent.right
            anchors.top: lockTitle.bottom
            anchors.topMargin: 42
            text: Lock.paused ? "已暂停" : (Lock.overlayVisible ? "已锁定" : "待命")
            color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.78)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
        }

        Text {
            id: lockHint
            visible: !Lock.configured
            y: 122
            width: parent.width
            wrapMode: Text.Wrap
            text: "点击设置 PIN 与要锁的程序"
            color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.75)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
        }

        Text {
            id: lockFooter
            anchors.bottom: parent.bottom
            text: "管理"
            color: Expressive.withAlpha(Expressive.contentTertiaryContainer, 0.72)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }
    }
}
