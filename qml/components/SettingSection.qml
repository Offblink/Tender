import QtQuick
import Tender

// Titled settings group container; children are stacked in a column.
Rectangle {
    id: root
    property string title: ""
    property real spacing: 8
    default property alias content: body.data

    width: parent ? parent.width : 320
    radius: Expressive.shapeXl
    color: Expressive.surfaceContainerLowLight
    border.width: 1
    border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
    implicitHeight: (titleText.visible ? 46 : 12) + body.implicitHeight + 16

    TenderText {
        id: titleText
        visible: root.title.length > 0
        x: 16
        y: 14
        text: root.title
        role: "titleMedium"
        color: Expressive.content
    }

    Column {
        id: body
        x: 12
        y: titleText.visible ? 46 : 12
        width: root.width - 24
        spacing: root.spacing
    }
}
