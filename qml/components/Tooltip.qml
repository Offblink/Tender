import QtQuick
import Tender

// Shared floating tooltip card. Position/size are owned by the caller
// (e.g. FileHoverTip positions it relative to the hovered card).
Rectangle {
    id: root
    property string text: ""
    property string detail: ""

    radius: Expressive.shapeMd
    color: Expressive.surfaceContainerHigh
    border.width: 1
    border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
    implicitHeight: col.implicitHeight + 20

    Column {
        id: col
        x: 12
        y: 10
        width: root.width - 24
        spacing: 4

        TenderText {
            role: "caption"
            width: parent.width
            visible: root.text.length > 0
            text: root.text
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: Expressive.content
            font.weight: 500
        }

        TenderText {
            role: "caption"
            width: parent.width
            visible: root.detail.length > 0
            text: root.detail
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
            color: Expressive.contentVariant
        }
    }
}
