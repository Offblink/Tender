import QtQuick
import ElevenToEight

Item {
    id: root
    property alias text: input.text
    property string placeholderText: "搜索"
    property bool onAccent: false
    readonly property bool inputActiveFocus: input.activeFocus
    signal edited(string value)
    signal accepted(string value)

    readonly property color foregroundColor: onAccent ? Metro.paper : Metro.ink
    readonly property color placeholderColor: onAccent ? Metro.paper : Metro.muted
    readonly property color underlineColor: input.activeFocus
        ? (onAccent ? Metro.paper : App.accentColor)
        : (onAccent ? Qt.rgba(1, 1, 1, 0.5) : Metro.line)

    implicitHeight: 40

    function forceFocus() {
        input.forceActiveFocus()
    }

    function setText(value) {
        input.text = value
    }

    function clear() {
        input.text = ""
    }

    // Magnifier: pure geometry, no image assets.
    Item {
        id: magnifier
        width: 18
        height: 18
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        opacity: input.activeFocus ? 1.0 : 0.55

        Rectangle {
            width: 11
            height: 11
            radius: 5.5
            color: "transparent"
            border.width: 2
            border.color: input.activeFocus ? (root.onAccent ? Metro.paper : App.accentColor) : root.placeholderColor
        }
        Rectangle {
            width: 2
            height: 7
            color: input.activeFocus ? (root.onAccent ? Metro.paper : App.accentColor) : root.placeholderColor
            x: 10
            y: 10
            rotation: -45
            transformOrigin: Item.TopLeft
        }
    }

    TextInput {
        id: input
        anchors.left: magnifier.right
        anchors.leftMargin: 10
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        clip: true
        selectByMouse: true
        color: root.foregroundColor
        selectionColor: App.accentColor
        selectedTextColor: App.onAccentColor
        font.family: Metro.fontFamily
        font.pixelSize: Metro.type.body.size
        font.weight: Metro.type.body.weight
        verticalAlignment: TextInput.AlignVCenter
        onTextChanged: root.edited(text)
        onAccepted: root.accepted(text)
    }

    Text {
        anchors.left: input.left
        anchors.verticalCenter: input.verticalCenter
        visible: input.text.length === 0
        text: root.placeholderText
        color: root.placeholderColor
        font.family: Metro.fontFamily
        font.pixelSize: Metro.type.body.size
        font.weight: Metro.type.body.weight
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 2
        radius: 0
        color: root.underlineColor
    }
}
