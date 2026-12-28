import QtQuick
import Tender

// Titled card container whose children are laid out in a vertical column.
Rectangle {
    id: card
    property string title: ""
    default property alias content: body.data
    width: parent ? parent.width : 0
    height: body.implicitHeight + 78
    radius: Expressive.shapeXl
    color: Expressive.surfaceContainerLowLight
    border.width: 1
    border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

    TenderText {
        x: 24
        y: 20
        text: card.title
        role: "titleMedium"
        color: Expressive.content
    }

    Column {
        id: body
        x: 24
        y: 54
        width: parent.width - 48
        spacing: 10
    }
}
