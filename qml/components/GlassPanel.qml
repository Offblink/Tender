import QtQuick
import Tender

// Surface/glass card container with optional title; children go into the
// content column (default property).
Rectangle {
    id: root
    property bool glass: true
    property string title: ""
    property real padding: 20
    default property alias content: body.data

    width: 320
    radius: Expressive.shapeXl
    color: root.glass ? Expressive.glassRegularBg : Expressive.surfaceContainerLow
    border.width: 1
    border.color: root.glass
        ? Expressive.glassBorder
        : Expressive.withAlpha(Expressive.outlineVariant, 0.5)

    implicitHeight: body.y + body.implicitHeight + root.padding

    TenderText {
        id: titleText
        visible: root.title.length > 0
        x: root.padding
        y: 18
        text: root.title
        role: "titleMedium"
        color: Expressive.content
    }

    Column {
        id: body
        x: root.padding
        y: root.title.length > 0 ? 54 : root.padding
        width: root.width - root.padding * 2
        spacing: 10
    }
}
