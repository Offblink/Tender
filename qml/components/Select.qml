import QtQuick
import Tender

// Self-drawn dropdown select (no QtQuick.Controls.Popup dependency).
//   Select {
//       width: 220
//       model: ["甲", "乙"]           // or [{ label, value }]
//       currentIndex: 0
//       onSelected: (i) => ...
//   }
Item {
    id: root
    property var model: []
    property int currentIndex: -1
    property string placeholder: "请选择"
    property bool open: false
    property int highlightedIndex: -1
    property int itemHeight: 34
    property real popupRadius: Expressive.shapeSm
    signal selected(int index)

    readonly property int itemCount: model ? model.length : 0

    function labelAt(i) {
        var it = root.model ? root.model[i] : undefined
        if (it === undefined || it === null)
            return ""
        return typeof it === "string" ? it : (it.label !== undefined ? String(it.label) : String(it))
    }

    function openMenu() {
        root.open = true
        root.highlightedIndex = root.currentIndex >= 0 ? root.currentIndex : (root.itemCount > 0 ? 0 : -1)
        root.forceActiveFocus()
    }

    function close() {
        root.open = false
        root.highlightedIndex = -1
    }

    function choose(i) {
        if (i < 0 || i >= root.itemCount)
            return
        root.currentIndex = i
        root.close()
        root.selected(i)
    }

    function moveHighlight(delta) {
        if (root.itemCount <= 0)
            return
        var i = root.highlightedIndex
        if (i < 0)
            i = delta > 0 ? 0 : root.itemCount - 1
        else
            i = (i + delta + root.itemCount) % root.itemCount
        root.highlightedIndex = i
    }

    implicitWidth: 200
    implicitHeight: 40
    focus: open

    Keys.onPressed: (event) => {
        if (!root.open)
            return
        if (event.key === Qt.Key_Down) {
            root.moveHighlight(1)
            event.accepted = true
        } else if (event.key === Qt.Key_Up) {
            root.moveHighlight(-1)
            event.accepted = true
        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            root.choose(root.highlightedIndex)
            event.accepted = true
        } else if (event.key === Qt.Key_Escape) {
            root.close()
            event.accepted = true
        }
    }

    Rectangle {
        id: box
        anchors.fill: parent
        radius: Expressive.shapeSm
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: root.open
            ? TenderTheme.accentColor
            : Expressive.withAlpha(Expressive.outlineVariant, 0.7)

        Behavior on border.color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }

        TenderText {
            role: "bodyMedium"
            anchors.left: parent.left
            anchors.leftMargin: 12
            anchors.right: arrow.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: root.currentIndex >= 0 ? root.labelAt(root.currentIndex) : root.placeholder
            color: root.currentIndex >= 0 ? Expressive.content : Expressive.contentVariant
            elide: Text.ElideRight
        }

        Text {
            id: arrow
            anchors.right: parent.right
            anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: root.open ? "\uE70E" : "\uE70D"
            color: Expressive.contentVariant
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 10
        }

        StateLayer {
            anchors.fill: parent
            radius: box.radius
            focusable: true
            hoverOpacity: 0
            pressOpacity: 0
            onClicked: root.open ? root.close() : root.openMenu()
        }
    }

    Rectangle {
        id: popup
        visible: root.open
        z: 1000
        y: root.height + 4
        width: root.width
        height: Math.min(root.itemCount, 8) * root.itemHeight + 8
        radius: root.popupRadius
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
        clip: true

        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: 4
            model: root.model
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height

            delegate: Item {
                readonly property bool current: index === root.highlightedIndex
                width: list.width
                height: root.itemHeight

                Rectangle {
                    anchors.fill: parent
                    radius: Expressive.shapeSm
                    color: parent.current
                        ? Expressive.withAlpha(TenderTheme.accentColor, 0.18)
                        : (itemMouse.containsMouse
                           ? Expressive.withAlpha(Expressive.content, 0.06)
                           : "transparent")
                }

                TenderText {
                    role: "bodyMedium"
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.labelAt(index)
                    elide: Text.ElideRight
                    color: index === root.currentIndex ? TenderTheme.accentColor : Expressive.content
                }

                MouseArea {
                    id: itemMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onEntered: root.highlightedIndex = index
                    onClicked: root.choose(index)
                }
            }
        }
    }
}
