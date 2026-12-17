import QtQuick
import Tender

Rectangle {
    id: root
    property alias text: input.text
    property string placeholderText: ""
    property int echoMode: TextInput.Normal
    property int maxLength: 128
    property bool inputFocus: input.activeFocus
    signal accepted()
    signal tabPressed()
    signal edited(string value)

    function forceFocus() {
        input.forceActiveFocus()
    }
    function clear() {
        input.text = ""
    }

    implicitHeight: 48
    radius: Expressive.shapeLg
    color: Expressive.surfaceContainerHighLight
    border.width: input.activeFocus ? 1.5 : 0
    border.color: App.accentColor

    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: 16
        anchors.rightMargin: 16
        verticalAlignment: TextInput.AlignVCenter
        color: Expressive.contentLight
        selectionColor: App.accentColor
        selectedTextColor: App.onAccentColor
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.body.size
        echoMode: root.echoMode
        maximumLength: root.maxLength
        passwordCharacter: "●"
        clip: true
        onAccepted: root.accepted()
        onTextEdited: root.edited(text)
        Keys.onTabPressed: (event) => {
            root.tabPressed()
            event.accepted = true
        }
    }

    Text {
        visible: input.text.length === 0
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        text: root.placeholderText
        color: Expressive.contentVariantLight
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.body.size
    }
}
