import QtQuick
import Tender

// Vertical drag/wheel value picker (hours, minutes).
Item {
    id: wheel
    property var values: []
    property int selectedIndex: 0
    signal selected(int index)

    readonly property int rowH: 32
    readonly property var paddedValues: ["", ""].concat(values, ["", ""])

    width: 92
    height: 160

    Rectangle {
        anchors.centerIn: parent
        width: parent.width - 10
        height: wheel.rowH
        radius: Expressive.shapeMd
        color: Expressive.withAlpha(TenderTheme.accentColor, 0.16)
        border.width: 1
        border.color: Expressive.withAlpha(TenderTheme.accentColor, 0.55)
    }

    ListView {
        id: listView
        anchors.fill: parent
        clip: true
        interactive: false
        model: wheel.paddedValues
        snapMode: ListView.SnapOneItem
        highlightRangeMode: ListView.StrictlyEnforceRange
        highlightFollowsCurrentItem: true
        highlightMoveDuration: 0
        preferredHighlightBegin: (wheel.height - wheel.rowH) / 2
        preferredHighlightEnd: (wheel.height + wheel.rowH) / 2
        boundsBehavior: Flickable.StopAtBounds

        delegate: Item {
            id: wheelRow
            readonly property real distance: Math.abs((index - 2) * wheel.rowH - listView.contentY) / wheel.rowH
            width: listView.width
            height: wheel.rowH

            Text {
                anchors.centerIn: parent
                text: wheel.values[index - 2] !== undefined ? wheel.values[index - 2] : ""
                color: wheelRow.distance < 0.5 ? TenderTheme.accentColor : Expressive.contentLight
                opacity: Math.max(0.25, 1 - wheelRow.distance * 0.3)
                font.family: Expressive.fontFamily
                font.pixelSize: wheelRow.distance < 0.5 ? 22 : 18
                font.weight: wheelRow.distance < 0.5 ? 600 : 400
            }
        }

        Component.onCompleted: Qt.callLater(function() {
            var idx = Math.max(0, Math.min(wheel.values.length - 1, wheel.selectedIndex))
            listView.currentIndex = idx + 2
            listView.contentY = idx * wheel.rowH
        })
    }

    onSelectedIndexChanged: {
        var idx = Math.max(0, Math.min(values.length - 1, selectedIndex))
        listView.currentIndex = idx + 2
        listView.contentY = idx * rowH
    }

    MouseArea {
        id: wheelMouse
        anchors.fill: parent
        preventStealing: true
        property real pressY: 0
        property real startContentY: 0
        property bool dragging: false

        onPressed: (mouse) => {
            pressY = mouse.y
            startContentY = listView.contentY
            dragging = false
        }
        onPositionChanged: (mouse) => {
            if (!pressed)
                return
            var dy = mouse.y - pressY
            if (Math.abs(dy) > 3)
                dragging = true
            if (dragging) {
                var maxY = Math.max(0, listView.contentHeight - listView.height)
                listView.contentY = Math.max(0, Math.min(maxY, startContentY - dy))
            }
        }
        onReleased: (mouse) => {
            if (dragging) {
                var idx = Math.round(listView.contentY / wheel.rowH)
                idx = Math.max(0, Math.min(wheel.values.length - 1, idx))
                listView.currentIndex = idx + 2
                listView.contentY = idx * wheel.rowH
                if (idx !== wheel.selectedIndex)
                    wheel.selected(idx)
            }
            dragging = false
        }
        onWheel: (wheelEvent) => {
            var step = wheelEvent.angleDelta.y > 0 ? -1 : 1
            var idx = Math.max(0, Math.min(wheel.values.length - 1, wheel.selectedIndex + step))
            if (idx !== wheel.selectedIndex)
                wheel.selected(idx)
            listView.currentIndex = idx + 2
            listView.contentY = idx * wheel.rowH
            wheelEvent.accepted = true
        }
    }
}
