import QtQuick
import Tender

Item {
    id: clockCard
    property Item dragRoot: null
    property var host: null
    x: dragRoot.dragId === "clock"
        ? dragRoot.dragX("clock")
        : dragRoot.visualSlotX("clock")
    y: dragRoot.dragId === "clock"
        ? dragRoot.dragY("clock")
        : dragRoot.visualSlotY("clock")
    width: dragRoot.fittedWidth("clock")
    height: Expressive.grid.tileLarge
    z: dragRoot.dragId === "clock" ? 20 : 0

    Behavior on x {
        enabled: dragRoot.dragId !== "clock" && (dragRoot.shiftAnim || dragRoot.settleId === "clock")
        NumberAnimation {
            duration: TenderTheme.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    Behavior on y {
        enabled: dragRoot.dragId !== "clock" && (dragRoot.shiftAnim || dragRoot.settleId === "clock")
        NumberAnimation {
            duration: TenderTheme.reducedMotion ? 1 : 180
            easing.type: Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    Tile {
        anchors.fill: parent
        tileSize: "large"
        flipable: true
        flipOnHover: true
        tileColor: TenderTheme.accentColor
        foreground: TenderTheme.accentInk
        title: "时钟"
        centerText: host.clockText
        backTitle: "日期"
        backText: host.dateText
        dragRoot: clockCard.dragRoot
        dragCardId: "clock"
    }
}
