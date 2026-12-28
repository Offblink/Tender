import QtQuick
import Tender

// Row of key caps followed by a description (shortcut reference lists).
Item {
    id: rowItem
    property var keys: []
    property string desc: ""
    width: parent ? parent.width : 0
    height: Math.max(30, descText.implicitHeight + 4)

    Row {
        id: keyFlow
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        Repeater {
            model: rowItem.keys
            delegate: KeyCap { label: modelData }
        }
    }
    TenderText {
        id: descText
        anchors.left: keyFlow.right
        anchors.leftMargin: 16
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        wrapMode: Text.Wrap
        text: rowItem.desc
        role: "bodyMedium"
        color: Expressive.contentVariant
    }
}
