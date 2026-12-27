import QtQuick
import Tender

Item {
    id: statusBar
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    height: 30
    Text {
        id: statusLeft
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.right: parent.horizontalCenter
        anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        text: File.statusText
        elide: Text.ElideRight
        color: Expressive.contentVariant
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.caption.size
    }
    Text {
        id: statusRight
        anchors.left: parent.horizontalCenter
        anchors.leftMargin: 8
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        horizontalAlignment: Text.AlignRight
        text: File.selectedFullName.length > 0 ? File.selectedFullName : File.viewPathText
        elide: Text.ElideMiddle
        color: Expressive.contentVariant
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.caption.size
    }
}
