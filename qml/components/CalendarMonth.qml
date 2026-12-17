import QtQuick
import Tender

/// Reusable Monday-first month grid. Used by the taskbar calendar flyout and
/// the reminder date picker. The parent owns viewYear/viewMonth/selectedDate;
/// the component only renders cells and reports date/wheel interactions.
Item {
    id: root

    property date today: new Date()
    property date selectedDate: new Date()
    property int viewYear: today.getFullYear()
    property int viewMonth: today.getMonth()
    property var marks: ({})   // "yyyy-MM-dd" -> array of color strings
    property var minDate: null // optional: dates before this day are disabled
    property real cellHeight: 48
    property real dayCircleSize: 34
    property bool showMarks: true

    signal dateSelected(date d)
    signal wheelFlipped(int delta)

    readonly property var weekNames: ["一", "二", "三", "四", "五", "六", "日"]
    readonly property real cellW: width / 7
    readonly property real circleY: showMarks ? 2 : (cellHeight - dayCircleSize) / 2

    implicitHeight: 26 + 6 * cellHeight
    height: implicitHeight

    function pad2(n) {
        return n < 10 ? "0" + n : "" + n
    }

    function formatDate(d) {
        return d.getFullYear() + "-" + pad2(d.getMonth() + 1) + "-" + pad2(d.getDate())
    }

    function sameDay(a, b) {
        return a.getFullYear() === b.getFullYear()
            && a.getMonth() === b.getMonth()
            && a.getDate() === b.getDate()
    }

    function dayDisabled(d) {
        if (!root.minDate)
            return false
        var minD = root.minDate
        var a = d.getFullYear() * 10000 + (d.getMonth() + 1) * 100 + d.getDate()
        var b = minD.getFullYear() * 10000 + (minD.getMonth() + 1) * 100 + minD.getDate()
        return a < b
    }

    function buildCells(y, m, currentDate, pickedDate, map) {
        var first = new Date(y, m, 1).getDay()
        var offset = (first + 6) % 7
        var list = []
        for (var i = 0; i < 42; ++i) {
            var d = new Date(y, m, 1 - offset + i)
            var key = formatDate(d)
            var colors = map && map[key] ? map[key] : []
            list.push({
                day: d.getDate(),
                y: d.getFullYear(),
                m: d.getMonth(),
                key: key,
                date: d,
                current: d.getFullYear() === y && d.getMonth() === m,
                today: sameDay(d, currentDate),
                selected: sameDay(d, pickedDate),
                colors: colors.slice(0, 3),
                count: colors.length,
                disabled: dayDisabled(d)
            })
        }
        return list
    }

    readonly property var cells: buildCells(viewYear, viewMonth, today, selectedDate, marks)

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        onWheel: (wheel) => {
            root.wheelFlipped(wheel.angleDelta.y > 0 ? -1 : 1)
            wheel.accepted = true
        }
    }

    Row {
        id: weekHeader
        x: 0
        y: 0
        width: parent.width
        height: 22

        Repeater {
            model: root.weekNames
            delegate: Text {
                width: root.cellW
                height: 22
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: modelData
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.labelMedium.size
            }
        }
    }

    Grid {
        id: dayGrid
        x: 0
        y: 26
        columns: 7

        Repeater {
            model: root.cells

            delegate: Item {
                id: dayCell
                property var cellData: modelData
                width: root.cellW
                height: root.cellHeight

                Rectangle {
                    id: dayCircle
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: root.circleY
                    width: root.dayCircleSize
                    height: root.dayCircleSize
                    radius: Expressive.shapeFull
                    color: dayCell.cellData.today
                        ? App.accentColor
                        : (dayCell.cellData.selected
                           ? Expressive.withAlpha(App.accentColor, 0.18)
                           : (cellMouse.containsMouse && !dayCell.cellData.disabled
                              ? Expressive.withAlpha(Expressive.content, 0.08)
                              : "transparent"))
                    border.width: dayCell.cellData.selected && !dayCell.cellData.today ? 1 : 0
                    border.color: App.accentColor
                    opacity: dayCell.cellData.disabled ? 0.35 : 1

                    Behavior on color {
                        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                    }
                }

                Text {
                    anchors.centerIn: dayCircle
                    text: dayCell.cellData.day
                    color: dayCell.cellData.today
                        ? App.onAccentColor
                        : (dayCell.cellData.selected ? App.accentColor : Expressive.content)
                    opacity: dayCell.cellData.disabled
                        ? 0.3 : (dayCell.cellData.current ? 1.0 : 0.35)
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: (dayCell.cellData.today || dayCell.cellData.selected) ? 600 : 400
                }

                Row {
                    visible: root.showMarks && dayCell.cellData.colors.length > 0
                    anchors.top: dayCircle.bottom
                    anchors.topMargin: 2
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 2

                    Repeater {
                        model: dayCell.cellData.colors
                        delegate: Rectangle {
                            width: 5
                            height: 5
                            radius: Expressive.shapeFull
                            color: modelData
                        }
                    }

                    Text {
                        visible: dayCell.cellData.count > 3
                        text: "+"
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: 9
                        font.weight: 600
                    }
                }

                MouseArea {
                    id: cellMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    enabled: !dayCell.cellData.disabled
                    onClicked: root.dateSelected(dayCell.cellData.date)
                    onWheel: (wheel) => {
                        root.wheelFlipped(wheel.angleDelta.y > 0 ? -1 : 1)
                        wheel.accepted = true
                    }
                }
            }
        }
    }
}
