import QtQuick
import Tender

Rectangle {
    id: awayCard
    property Item dragRoot: null
    property var host: null
    readonly property bool hovered: awayCardMouse.containsMouse
        && dragRoot.dragId === ""
    readonly property var recent: {
        var out = []
        var list = Away.exchanges || []
        for (var i = 0; i < list.length && out.length < 3; ++i) {
            var e = list[i]
            if (e.summary && e.summary.length > 0 && e.status !== "open")
                out.push(e)
        }
        return out
    }
    readonly property real naturalWidth: Math.max(272, Math.min(340,
        Math.max(awayTitle.implicitWidth, awaySubtitle.implicitWidth,
                 awayRecentLabel.implicitWidth, 180) + 40))
    x: dragRoot.dragId === "away"
        ? dragRoot.dragX("away")
        : dragRoot.visualSlotX("away")
    y: dragRoot.dragId === "away"
        ? dragRoot.dragY("away")
        : dragRoot.visualSlotY("away")
    width: dragRoot.fittedWidth("away")
    visible: width >= 200
    height: Expressive.grid.tileLarge
    z: dragRoot.dragId === "away" ? 20 : (hovered ? 5 : 0)
    radius: Expressive.shapeXl
    color: Expressive.surfaceContainerHigh
    clip: true
    scale: hovered ? 1.014 : 1.0

    Behavior on scale {
        enabled: !App.reducedMotion
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    transform: Translate {
        y: awayCard.hovered ? -2 : 0
        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
    }

    Behavior on x {
        enabled: dragRoot.dragId !== "away" && (dragRoot.shiftAnim || dragRoot.settleId === "away")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    Behavior on y {
        enabled: dragRoot.dragId !== "away" && (dragRoot.shiftAnim || dragRoot.settleId === "away")
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    MouseArea {
        id: awayCardMouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        preventStealing: true
        property bool dragged: false

        onPressed: (mouse) => {
            dragged = false
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.beginDrag("away", p)
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            var p = mapToItem(dragRoot, mouse.x, mouse.y)
            dragRoot.updateDrag("away", p)
            if (dragRoot.didDrag)
                dragged = true
        }
        onReleased: (mouse) => {
            if (dragRoot.didDrag)
                dragged = true
            dragRoot.endDrag("away")
            if (!dragged) {
                var origin = awayCard.mapToItem(host.contentItem, 0, 0)
                App.openPageFromCover("away", host.x + origin.x, host.y + origin.y,
                                      awayCard.width, awayCard.height,
                                      awayCard.radius, awayCard.color, "离开一下")
            }
            dragged = false
        }
        onCanceled: {
            dragRoot.endDrag("away")
            dragged = false
        }
    }

    CardHoverTint { hovered: awayCard.hovered }

    Item {
        anchors.fill: parent
        anchors.margins: 20

        Text {
            id: awayTitle
            width: parent.width - 60
            elide: Text.ElideRight
            text: "离开一下"
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.titleMedium.size
            font.weight: Expressive.type.titleMedium.weight
        }

        Toggle {
            id: awayToggle
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: -4
            checked: Away.enabled
            onToggled: (c) => host.requestAwayToggle(c)
        }

        Text {
            id: awaySubtitle
            anchors.top: awayTitle.bottom
            anchors.topMargin: 2
            width: parent.width - 56
            elide: Text.ElideRight
            text: host.awayStatusText()
            color: (Away.error.length > 0 && !Away.busy)
                   ? Expressive.error
                   : (Away.busy || Away.activePeer.length > 0
                      ? Expressive.primaryLight
                      : Expressive.withAlpha(Expressive.content, 0.78))
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelMedium.size
        }

        // Clicking "去设置" when unconfigured jumps to settings.
        MouseArea {
            visible: !Away.apiConfigured
            anchors.fill: awaySubtitle
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            preventStealing: true
            onClicked: App.openPage("settings")
        }

        Text {
            id: awayRecentLabel
            anchors.top: awaySubtitle.bottom
            anchors.topMargin: 10
            visible: awayCard.recent.length > 0
            text: "最近对话"
            color: Expressive.withAlpha(Expressive.content, 0.6)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }

        Rectangle {
            visible: awayRecentLabel.visible && Away.unread > 0
            anchors.left: awayRecentLabel.right
            anchors.leftMargin: 6
            anchors.verticalCenter: awayRecentLabel.verticalCenter
            width: 8
            height: 8
            radius: 4
            color: Expressive.primaryLight
        }

        Column {
            id: awayRecentCol
            anchors.top: awayRecentLabel.bottom
            anchors.topMargin: 2
            width: parent.width
            spacing: 4
            Repeater {
                model: awayCard.recent
                delegate: Item {
                    width: awayRecentCol.width
                    height: 40

                    Rectangle {
                        anchors.fill: parent
                        radius: Expressive.shapeMd
                        color: Expressive.withAlpha(Expressive.content, 0.06)
                    }

                    Text {
                        id: awayRoleIcon
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.top: parent.top
                        anchors.topMargin: 4
                        text: modelData.role === "requester" ? "→" : "←"
                        color: modelData.status === "closed"
                               ? Expressive.primaryLight
                               : Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Rectangle {
                        visible: index === 0 && Away.unread > 0
                        anchors.left: awayRoleIcon.right
                        anchors.leftMargin: 3
                        anchors.top: parent.top
                        anchors.topMargin: 9
                        width: 6
                        height: 6
                        radius: 3
                        color: Expressive.primaryLight
                    }

                    Text {
                        anchors.left: awayRoleIcon.right
                        anchors.leftMargin: (index === 0 && Away.unread > 0) ? 14 : 6
                        anchors.right: awayTimeText.left
                        anchors.rightMargin: 6
                        anchors.top: parent.top
                        anchors.topMargin: 3
                        elide: Text.ElideRight
                        text: (modelData.peerName && modelData.peerName.length > 0
                               ? modelData.peerName : modelData.peerDeviceId)
                              + (modelData.role === "requester" ? " · 我请求" : " · 请求我")
                        color: Expressive.withAlpha(Expressive.content, 0.75)
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        id: awayTimeText
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.top: parent.top
                        anchors.topMargin: 3
                        text: host.formatAwayTime(modelData.closedAt)
                        color: Expressive.withAlpha(Expressive.content, 0.55)
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        anchors.left: awayRoleIcon.right
                        anchors.leftMargin: 6
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.top: parent.top
                        anchors.topMargin: 20
                        elide: Text.ElideRight
                        text: modelData.summary
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
            }
        }

        Text {
            id: awayEmptyText
            visible: awayCard.recent.length === 0
            anchors.top: awaySubtitle.bottom
            anchors.topMargin: 14
            width: parent.width
            wrapMode: Text.Wrap
            text: Away.error.length > 0 && !Away.busy
                  ? Away.error
                  : (!Away.apiConfigured
                     ? "在设置中填写 API 地址、模型和 API Key 后即可启用。"
                     : ((Away.trustedPeers || []).length === 0
                        ? "需要先在「附近传输」配对并信任至少一台设备。"
                        : (Away.enabled
                           ? "已开启，等待已信任设备发来请求。处理过程和总结会显示在这里。"
                           : "已关闭。开启后，已信任设备可请求本机文件操作。")))
            color: (Away.error.length > 0 && !Away.busy)
                   ? Expressive.error
                   : Expressive.withAlpha(Expressive.content, 0.72)
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }
    }
}
