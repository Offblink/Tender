import QtQuick
import Tender

Item {
    id: root
    property alias text: input.text
    property string placeholderText: "搜索"
    property bool onAccent: false
    property string hintMode: ""
    property string hintText: ""
    readonly property bool inputActiveFocus: input.activeFocus
    signal edited(string value)
    signal accepted(string value)
    signal webSearchRequested(string value)
    signal navigateRequested(int delta)
    signal completeRequested()

    readonly property color foregroundColor: onAccent
        ? Expressive.contrastColor(Expressive.surface)
        : Expressive.contentLight
    readonly property color placeholderColor: onAccent
        ? Expressive.withAlpha(foregroundColor, 0.65)
        : Expressive.contentVariantLight
    readonly property bool hovered: hoverHandler.hovered

    implicitHeight: 48

    HoverHandler {
        id: hoverHandler
        cursorShape: Qt.IBeamCursor
    }

    function forceFocus() {
        input.forceActiveFocus()
    }

    function setText(value) {
        input.text = value
        input.cursorPosition = input.text.length
    }

    function clear() {
        input.text = ""
    }

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeFull
        color: root.onAccent
            ? Expressive.withAlpha(root.foregroundColor, root.hovered ? 0.18 : 0.12)
            : (root.hovered ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerHighLight)
        border.width: input.activeFocus ? 1.5 : (root.hovered ? 1 : 0)
        border.color: input.activeFocus
            ? (root.onAccent ? Expressive.withAlpha(root.foregroundColor, 0.55) : App.accentColor)
            : Expressive.withAlpha(root.foregroundColor, 0.45)

        Behavior on color {
            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
        }
        Behavior on border.color {
            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
        }
        Behavior on border.width {
            NumberAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton
        cursorShape: Qt.IBeamCursor
        onClicked: input.forceActiveFocus()
    }

    // Magnifier: pure geometry, no image assets.
    Item {
        id: magnifier
        width: 18
        height: 18
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        opacity: input.activeFocus || root.hovered ? 1.0 : 0.7
        scale: root.hovered ? 1.08 : 1.0

        Behavior on opacity {
            NumberAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
        }
        Behavior on scale {
            enabled: !App.reducedMotion
            NumberAnimation {
                duration: 160
                easing.type: Easing.OutCubic
            }
        }

        Rectangle {
            width: 11
            height: 11
            radius: 5.5
            color: "transparent"
            border.width: 2
            border.color: input.activeFocus ? root.foregroundColor : root.placeholderColor
        }
        Rectangle {
            width: 2
            height: 7
            color: input.activeFocus ? root.foregroundColor : root.placeholderColor
            x: 10
            y: 10
            rotation: -45
            transformOrigin: Item.TopLeft
        }
    }

    Text {
        id: hint
        x: input.x + input.contentWidth + 2
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(0, input.x + input.width - x)
        visible: root.hintMode.length > 0 && root.hintText.length > 0 && input.text.length > 0
        text: root.hintMode === "suffix" ? root.hintText : (" \u27A1 " + root.hintText)
        elide: Text.ElideRight
        clip: true
        color: Expressive.withAlpha(root.foregroundColor, 0.55)
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.body.size
        font.weight: Expressive.type.body.weight
    }

    TextInput {
        id: input
        anchors.left: magnifier.right
        anchors.leftMargin: 10
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        clip: true
        selectByMouse: true
        color: root.foregroundColor
        selectionColor: App.accentColor
        selectedTextColor: App.onAccentColor
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.body.size
        font.weight: Expressive.type.body.weight
        verticalAlignment: TextInput.AlignVCenter
        onTextChanged: root.edited(text)
        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                if ((event.modifiers & Qt.ControlModifier) !== 0)
                    root.webSearchRequested(input.text)
                else
                    root.accepted(input.text)
                event.accepted = true
            } else if (event.key === Qt.Key_Tab) {
                root.completeRequested()
                event.accepted = true
            } else if (input.text.length > 0 && event.key === Qt.Key_Up) {
                root.navigateRequested(-1)
                event.accepted = true
            } else if (input.text.length > 0 && event.key === Qt.Key_Down) {
                root.navigateRequested(1)
                event.accepted = true
            }
        }
    }

    Text {
        anchors.left: input.left
        anchors.verticalCenter: input.verticalCenter
        visible: input.text.length === 0
        text: root.placeholderText
        color: root.placeholderColor
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.body.size
        font.weight: Expressive.type.body.weight
    }
}
