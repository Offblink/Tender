import QtQuick
import Tender

// Settings row showing a path value with a browse button.
Rectangle {
    id: root
    property string label: ""
    property string value: ""
    property string placeholder: ""
    property string buttonText: "选择…"
    signal browse()

    width: parent ? parent.width : 0
    height: 64
    radius: Expressive.shapeLg
    color: Expressive.surfaceContainerLowLight
    border.width: 1
    border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

    Column {
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.right: browseButton.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 3

        TenderText {
            text: root.label
            role: "bodyMedium"
            color: Expressive.content
        }
        TenderText {
            width: parent.width
            text: root.value.length > 0 ? root.value : root.placeholder
            role: "caption"
            color: root.value.length > 0
                ? Expressive.contentVariant
                : Expressive.withAlpha(Expressive.contentVariant, 0.7)
            elide: Text.ElideMiddle
        }
    }

    Button {
        id: browseButton
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        text: root.buttonText
        buttonRole: 2
        onClicked: root.browse()
    }
}
