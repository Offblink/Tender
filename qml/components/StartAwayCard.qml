import QtQuick
import Tender

Rectangle {
    id: awayCard
    property Item dragRoot: null
    property var host: null
    readonly property bool hovered: awayCardMouse.containsMouse
        && dragRoot.dragId === ""
    readonly property var recent: {
        var list = Away.sessions || []
        var sorted = []
        for (var i = 0; i < list.length; ++i)
            sorted.push(list[i])
        sorted.sort(function(a, b) {
            var fa = a.favorite ? 1 : 0
            var fb = b.favorite ? 1 : 0
            if (fa !== fb)
                return fb - fa
            var ta = String(a.updatedAt || a.createdAt || "")
            var tb = String(b.updatedAt || b.createdAt || "")
            if (ta < tb)
                return 1
            if (ta > tb)
                return -1
            return 0
        })
        var out = []
        for (var j = 0; j < sorted.length && out.length < 3; ++j) {
            if (sorted[j].lastText && sorted[j].lastText.length > 0)
                out.push(sorted[j])
        }
        return out
    }
    readonly property real naturalWidth: Math.max(272, Math.min(340,
        Math.max(awayTitle.implicitWidth, awaySubtitle.implicitWidth,
                 awayRecentLabel.implicitWidth, awayEmptyHint.implicitWidth, 180) + 40))

    function previewText(md) {
        if (!md || md.length === 0)
            return ""
        return Away.renderMarkdownPreview(String(md))
    }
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
        enabled: !TenderTheme.reducedMotion
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    transform: Translate {
        y: awayCard.hovered ? -2 : 0
        Behavior on y {
            NumberAnimation {
                duration: TenderTheme.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
    }

    Behavior on x {
        enabled: dragRoot.dragId !== "away" && (dragRoot.shiftAnim || dragRoot.settleId === "away")
        NumberAnimation {
            duration: TenderTheme.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    Behavior on y {
        enabled: dragRoot.dragId !== "away" && (dragRoot.shiftAnim || dragRoot.settleId === "away")
        NumberAnimation {
            duration: TenderTheme.reducedMotion ? 1 : 180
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
                                      awayCard.radius, awayCard.color, "附近")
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

        TenderText {
            role: "titleMedium"
            id: awayTitle
            width: parent.width - 60
            elide: Text.ElideRight
            text: "附近"
            color: Expressive.content
        }

        Toggle {
            id: awayToggle
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.topMargin: -4
            checked: Away.enabled
            onToggled: (c) => host.requestAwayToggle(c)
        }

        TenderText {
            role: "labelMedium"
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
        }

        // Clicking "去设置" when unconfigured jumps to settings.
        MouseArea {
            visible: !Away.apiConfigured
            anchors.fill: awaySubtitle
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            preventStealing: true
            onClicked: {
                App.settingsSection = "away"
                App.openPage("settings")
            }
        }

        TenderText {
            role: "caption"
            id: awayEmptyHint
            anchors.top: awaySubtitle.bottom
            anchors.topMargin: 10
            width: parent.width
            visible: awayCard.recent.length === 0
            elide: Text.ElideRight
            text: "还没有对话 · 点击开始聊天"
            color: Expressive.withAlpha(Expressive.content, 0.6)
        }

        TenderText {
            role: "caption"
            id: awayRecentLabel
            anchors.top: awaySubtitle.bottom
            anchors.topMargin: 10
            visible: awayCard.recent.length > 0
            text: "最近对话"
            color: Expressive.withAlpha(Expressive.content, 0.6)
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

                    TenderText {
                        role: "caption"
                        id: awayRoleIcon
                        anchors.left: parent.left
                        anchors.leftMargin: 8
                        anchors.top: parent.top
                        anchors.topMargin: 4
                        text: modelData.lastSender === "me"
                              ? (modelData.lastVia === "courier" ? "我·信使" : "我")
                              : (modelData.lastVia === "courier" ? "对方信使" : "对方")
                        color: Expressive.primaryLight
                    }

                    Rectangle {
                        visible: Number(modelData.unreadCount || 0) > 0
                        anchors.left: awayRoleIcon.right
                        anchors.leftMargin: 3
                        anchors.top: parent.top
                        anchors.topMargin: 9
                        width: 6
                        height: 6
                        radius: 3
                        color: Expressive.error
                    }

                    TenderText {
                        role: "caption"
                        anchors.left: awayRoleIcon.right
                        anchors.leftMargin: Number(modelData.unreadCount || 0) > 0 ? 14 : 6
                        anchors.right: awayTimeText.left
                        anchors.rightMargin: 6
                        anchors.top: parent.top
                        anchors.topMargin: 3
                        elide: Text.ElideRight
                        text: modelData.title && modelData.title.length > 0
                              ? modelData.title
                              : (modelData.peerName && modelData.peerName.length > 0
                                 ? modelData.peerName : modelData.peerDeviceId)
                        color: Expressive.withAlpha(Expressive.content, 0.75)
                    }

                    TenderText {
                        role: "caption"
                        id: awayTimeText
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.top: parent.top
                        anchors.topMargin: 3
                        text: host.formatAwayTime(modelData.lastAt)
                        color: Expressive.withAlpha(Expressive.content, 0.55)
                    }

                    Text {
                        anchors.left: awayRoleIcon.right
                        anchors.leftMargin: 6
                        anchors.right: parent.right
                        anchors.rightMargin: 8
                        anchors.top: parent.top
                        anchors.topMargin: 20
                        elide: Text.ElideRight
                        wrapMode: Text.NoWrap
                        maximumLineCount: 1
                        text: awayCard.previewText(modelData.lastText)
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                        font.weight: Expressive.type.caption.weight
                    }
                }
            }
        }
    }
}
