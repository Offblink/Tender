import QtQuick
import Tender

// Accent-dotted bullet paragraph.
Row {
    id: bulletRoot
    property string bodyText: ""
    width: parent ? parent.width : 0
    spacing: 10

    Rectangle {
        width: 6
        height: 6
        radius: 3
        color: TenderTheme.accentColor
        anchors.top: parent.top
        anchors.topMargin: 7
    }
    TenderText {
        width: bulletRoot.width - 16
        wrapMode: Text.Wrap
        text: bulletRoot.bodyText
        role: "bodyMedium"
        color: Expressive.contentVariant
        lineHeight: 1.25
    }
}
