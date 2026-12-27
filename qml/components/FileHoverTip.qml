import QtQuick
import Tender

Item {
    id: fileHoverRoot
    property var host: null
    anchors.fill: parent
    z: 950

    function stopTimer() {
        cardHoverTimer.stop()
    }

    function restartTimer() {
        cardHoverTimer.restart()
    }

    Timer {
        id: cardHoverTimer
        interval: 300
        repeat: false
        onTriggered: {
            if (host.hoverCardPath.length === 0 || host.renamePath.length > 0
                    || host.menuOpen || host.marqueePressed || host.marqueeActive
                    || host.draggingCard !== null)
                return
            host.hoverCardActive = true
        }
    }

    TextMetrics {
        id: fileTipCreatedMetrics
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.caption.size
        font.weight: 500
        text: host.hoverCardCreatedLabel
    }
    TextMetrics {
        id: fileTipModifiedMetrics
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.caption.size
        font.weight: 400
        text: host.hoverCardModifiedLabel
    }

    Rectangle {
        id: fileHoverTip
        visible: host.hoverCardActive && host.hoverCardPath.length > 0
                 && host.renamePath.length === 0 && !host.menuOpen
                 && !host.marqueePressed && !host.marqueeActive
                 && host.draggingCard === null
        z: 950
        width: Math.ceil(Math.min(300, Math.max(112,
                   Math.max(fileTipCreatedMetrics.advanceWidth,
                            fileTipModifiedMetrics.advanceWidth) + 24)))
        height: fileTipCol.implicitHeight + 20
        radius: Expressive.shapeMd
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
        x: (host.hoverCardX + 16 + width > host.width - 8)
            ? Math.max(8, host.hoverCardX - width - 16)
            : Math.max(8, Math.min(host.hoverCardX + 16, host.width - width - 8))
        y: (host.hoverCardY + 20 + height > host.height - 8)
            ? Math.max(8, host.hoverCardY - height - 20)
            : Math.max(8, Math.min(host.hoverCardY + 20, host.height - height - 8))

        Column {
            id: fileTipCol
            x: 12
            y: 10
            width: fileHoverTip.width - 24
            spacing: 4

            Text {
                width: parent.width
                text: host.hoverCardCreatedLabel
                wrapMode: Text.NoWrap
                elide: Text.ElideRight
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
                font.weight: 500
            }

            Text {
                width: parent.width
                text: host.hoverCardModifiedLabel
                wrapMode: Text.NoWrap
                elide: Text.ElideRight
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }
    }
}
