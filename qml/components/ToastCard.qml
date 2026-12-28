import QtQuick
import Tender

// Floating toast card with an optional inline action. The host controls
// visibility and lifetime (Timer or C++ signal).
Rectangle {
    id: root
    property string message: ""
    property string actionText: ""
    readonly property bool actionVisible: actionText.length > 0
    signal actionClicked()

    implicitWidth: contentRow.implicitWidth + 36
    implicitHeight: 48
    radius: Expressive.shapeFull
    color: Expressive.surfaceContainerHighest
    border.width: 1
    border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)

    Row {
        id: contentRow
        anchors.centerIn: parent
        spacing: 12

        TenderText {
            id: msg
            anchors.verticalCenter: parent.verticalCenter
            text: root.message
            role: "bodyMedium"
            color: Expressive.content
        }
        Button {
            visible: root.actionVisible
            anchors.verticalCenter: parent.verticalCenter
            text: root.actionText
            buttonRole: 3
            implicitHeight: 32
            onClicked: root.actionClicked()
        }
    }
}
