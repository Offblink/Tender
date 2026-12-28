import QtQuick
import Tender

Rectangle {
    id: root
    property string text: "1"

    width: Math.max(20, badgeText.implicitWidth + 12)
    height: 20
    radius: Expressive.shapeFull
    color: TenderTheme.accentColor

    TenderText {
        role: "labelMedium"
        id: badgeText
        anchors.centerIn: parent
        text: root.text
        color: TenderTheme.accentInk
    }
}
