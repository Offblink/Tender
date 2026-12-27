import QtQuick
import Tender

Rectangle {
    id: nearbyCard
    property Item dragRoot: null
    property var host: null
    readonly property bool hovered: nearbyCardMouse.containsMouse
        && dragRoot.dragId === ""
    readonly property real naturalWidth: Math.max(252, Math.min(320,
        Math.max(nearbyTitle.implicitWidth, nearbySubtitle.implicitWidth,
                 nearbyState.implicitWidth, nearbyFooter.implicitWidth) + 40))
    x: dragRoot.dragId === "nearby"
        ? dragRoot.dragX("nearby")
        : dragRoot.visualSlotX("nearby")
    y: dragRoot.dragId === "nearby"
        ? dragRoot.dragY("nearby")
        : dragRoot.visualSlotY("nearby")
    width: dragRoot.fittedWidth("nearby")
    visible: width >= 200
    height: Expressive.grid.tileLarge
    z: dragRoot.dragId === "nearby" ? 20 : (hovered ? 5 : 0)
    radius: Expressive.shapeXl
    color: Expressive.surfaceContainerHigh
    clip: true
    scale: hovered ? 1.014 : 1.0

    Behavior on scale {
        enabled: !App.reducedMotion
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    transform: Translate {
        y: nearbyCard.hovered ? -2 : 0
        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
    }

    Behavior on x {
        enabled: dragRoot.dragId !== "nearby" && (dragRoot.shiftAnim || dragRoot.settleId === "nearby")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    Behavior on y {
        enabled: dragRoot.dragId !== "nearby" && (dragRoot.shiftAnim || dragRoot.settleId === "nearby")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    MouseArea {
        id: nearbyCardMouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        property bool dragged: false

        onPressed: (mouse) => {
            dragged = false
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.beginDrag("nearby", p)
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.updateDrag("nearby", p)
            if (dragRoot.didDrag)
                dragged = true
        }
        onReleased: (mouse) => {
            if (dragRoot.didDrag)
                dragged = true
            dragRoot.endDrag("nearby")
            if (!dragged) {
                var origin = nearbyCard.mapToItem(host.contentItem, 0, 0)
                App.openPageFromCover("nearby", host.x + origin.x, host.y + origin.y,
                                      nearbyCard.width, nearbyCard.height,
                                      nearbyCard.radius, nearbyCard.color, "附近传输")
            }
            dragged = false
        }
        onCanceled: {
            dragRoot.endDrag("nearby")
            dragged = false
        }
    }

    CardHoverTint { hovered: nearbyCard.hovered }

    Item {
        anchors.fill: parent
        anchors.margins: 20

        Text {
            id: nearbyTitle
            text: "附近传输"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: Expressive.type.titleMedium.weight
        }

        Text {
            id: nearbyCardIcon
            anchors.right: parent.right
            anchors.top: parent.top
            text: "\uE701"
            color: Expressive.withAlpha(Expressive.content, nearbyCard.hovered ? 1.0 : 0.7)
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 14
            Behavior on color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
        }

        Text {
            id: nearbySubtitle
            anchors.top: nearbyTitle.bottom
            anchors.topMargin: 2
            width: parent.width
            elide: Text.ElideRight
            text: !Nearby.enabled
                  ? "无需同一网络 · 未启用"
                  : (Nearby.busy ? (Nearby.role === "send" ? "发送中 · " : "接收中 · ") + Nearby.statusText
                                 : "无需同一网络 · 已启用")
            color: Expressive.withAlpha(Expressive.content, 0.78)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
        }

        Text {
            id: nearbyState
            anchors.top: nearbyTitle.bottom
            anchors.topMargin: 26
            width: parent.width
            elide: Text.ElideRight
            text: !Nearby.enabled
                  ? "点击开启"
                  : (Nearby.busy
                     ? (Nearby.peerName.length > 0 ? Nearby.peerName : "连接中…")
                     : "靠近即可传输大文件")
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: 24
            font.weight: 500
        }

        Text {
            id: nearbyFooter
            anchors.bottom: parent.bottom
            text: !Nearby.enabled
                  ? "启用附近传输"
                  : (Nearby.busy ? "查看进度" : "接收 / 发送")
            color: Expressive.withAlpha(Expressive.content, 0.72)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }
    }
}
