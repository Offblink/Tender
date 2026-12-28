import QtQuick
import Tender

// M3-style segmented control (single selection).
// model: array of labels; current: selected index.
Item {
    id: root
    property var model: []
    property int current: 0
    signal selected(int index)

    implicitWidth: row.implicitWidth + 8
    implicitHeight: 40

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeFull
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
    }

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 4

        Repeater {
            model: root.model
            delegate: Item {
                id: seg
                readonly property bool selected: index === root.current
                implicitWidth: segLabel.implicitWidth + 28
                implicitHeight: 32

                Rectangle {
                    anchors.fill: parent
                    radius: Expressive.shapeFull
                    color: seg.selected ? TenderTheme.accentColor : "transparent"
                    Behavior on color {
                        ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
                    }
                }
                TenderText {
                    id: segLabel
                    anchors.centerIn: parent
                    text: modelData
                    role: "labelLarge"
                    color: seg.selected ? TenderTheme.accentInk : Expressive.contentVariant
                }
                StateLayer {
                    anchors.fill: parent
                    radius: Expressive.shapeFull
                    focusable: true
                    hoverOpacity: 0.06
                    pressOpacity: 0.12
                    onClicked: root.selected(index)
                }
            }
        }
    }
}
