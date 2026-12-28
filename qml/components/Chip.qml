import QtQuick
import Tender

// M3 filter chip: single option with selected state.
Rectangle {
    id: chip
    property string label: ""
    property bool selected: false
    signal clicked()
    implicitWidth: chipLabel.implicitWidth + 24
    implicitHeight: 30
    radius: Expressive.shapeFull
    color: chip.selected ? Expressive.secondaryContainer
                         : (layer.hovered ? Expressive.hover : Expressive.surfaceContainerHigh)
    border.width: 1
    border.color: chip.selected ? Expressive.primary : Expressive.withAlpha(Expressive.outlineVariant, 0.5)

    TenderText {
        id: chipLabel
        anchors.centerIn: parent
        text: chip.label
        role: "labelMedium"
        color: chip.selected ? Expressive.contentSecondaryContainer : Expressive.content
    }

    StateLayer {
        id: layer
        anchors.fill: parent
        radius: Expressive.shapeFull
        focusable: true
        hoverOpacity: 0
        pressOpacity: 0.08
        onClicked: chip.clicked()
    }
}
