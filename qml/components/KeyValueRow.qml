import QtQuick
import Tender

// Label/value row for info panels and summaries.
Item {
    id: root
    property string label: ""
    property string value: ""
    property bool mono: false

    width: parent ? parent.width : 0
    height: Math.max(labelText.implicitHeight, valueText.implicitHeight) + 8

    TenderText {
        id: labelText
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        text: root.label
        role: "bodyMedium"
        color: Expressive.contentVariant
    }
    TenderText {
        id: valueText
        anchors.right: parent.right
        anchors.left: labelText.right
        anchors.leftMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        horizontalAlignment: Text.AlignRight
        elide: Text.ElideRight
        text: root.value
        role: "bodyMedium"
        color: Expressive.content
        font.family: root.mono ? "Consolas" : Expressive.fontFamily
    }
}
