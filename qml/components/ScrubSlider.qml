import QtQuick
import Tender

// Scrub slider used by media timelines and volume overlays.
// Emits scrubStarted / scrubMoved / scrubFinished with a 0..1 fraction.
Item {
    id: sl
    property real value: 0
    property bool dragging: false
    property real dragValue: 0
    property var marks: []
    signal scrubStarted(real frac)
    signal scrubMoved(real frac)
    signal scrubFinished(real frac)
    signal hovered(real frac)
    signal hoverExited()

    function fracAt(px) {
        return Math.max(0, Math.min(1, px / Math.max(1, width)))
    }

    readonly property real shown: sl.dragging ? sl.dragValue : Math.max(0, Math.min(1, sl.value))

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: 4
        radius: 2
        color: Expressive.surfaceContainerHighest
        Rectangle {
            width: parent.width * sl.shown
            height: parent.height
            radius: 2
            color: TenderTheme.accentColor
        }
    }
    Repeater {
        model: sl.marks
        delegate: Rectangle {
            width: 2
            height: 9
            radius: 1
            color: TenderTheme.accentColor
            opacity: 0.9
            anchors.verticalCenter: parent.verticalCenter
            x: Math.max(0, Math.min(1, Number(modelData))) * (sl.width - width)
        }
    }
    Rectangle {
        width: 12
        height: 12
        radius: 6
        color: TenderTheme.accentColor
        anchors.verticalCenter: parent.verticalCenter
        x: sl.shown * (sl.width - width)
    }
    MouseArea {
        anchors.fill: parent
        anchors.topMargin: -8
        anchors.bottomMargin: -8
        acceptedButtons: Qt.LeftButton
        hoverEnabled: true
        onPressed: (mouse) => {
            sl.dragging = true
            sl.dragValue = sl.fracAt(mouse.x)
            sl.scrubStarted(sl.dragValue)
        }
        onPositionChanged: (mouse) => {
            if (sl.dragging) {
                sl.dragValue = sl.fracAt(mouse.x)
                sl.scrubMoved(sl.dragValue)
                return
            }
            sl.hovered(sl.fracAt(mouse.x))
        }
        onReleased: (mouse) => {
            if (!sl.dragging)
                return
            var f = sl.fracAt(mouse.x)
            sl.dragValue = f
            sl.dragging = false
            sl.scrubFinished(f)
        }
        onExited: sl.hoverExited()
        onCanceled: {
            sl.dragging = false
        }
    }
}
