import QtQuick
import Tender

// Card for the file window grid, modeled after the StartScreen app tiles.
Item {
    id: root
    property string name: ""
    property string iconKind: "file"
    property string iconFile: ""
    property bool selected: false
    property bool hidden: false
    property bool cut: false
    property bool showDeleted: false
    property string deletedText: ""

    signal clicked(bool ctrl, bool shift)
    signal doubleClicked(bool ctrl, bool shift)
    signal rightClicked(real localX, real localY)

    readonly property bool hovered: hover.hovered

    scale: mouse.pressed ? 0.975 : 1.0
    opacity: cut ? 0.55 : (hidden ? 0.72 : 1.0)

    Behavior on scale {
        enabled: !App.reducedMotion
        NumberAnimation {
            duration: mouse.pressed ? 90 : 180
            easing.type: Easing.OutCubic
        }
    }
    Behavior on opacity {
        enabled: !App.reducedMotion
        NumberAnimation { duration: Expressive.motionExpressiveFastEffects }
    }

    HoverHandler {
        id: hover
    }

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeLgInc
        color: root.selected
            ? Expressive.withAlpha(App.accentColor, 0.22)
            : (root.hovered ? Expressive.surfaceContainerHigh : Expressive.surfaceContainerLow)
        border.width: root.selected ? 2 : (root.hovered ? 1 : 0)
        border.color: root.selected
            ? App.accentColor
            : Expressive.withAlpha(Expressive.outlineVariant, 0.7)

        Behavior on color {
            ColorAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
            }
        }

        Image {
            id: customIcon
            visible: root.iconFile.length > 0 && status !== Image.Error
            anchors.horizontalCenter: parent.horizontalCenter
            y: 24
            width: 52
            height: 52
            source: root.iconFile
            sourceSize.width: 104
            sourceSize.height: 104
            fillMode: Image.PreserveAspectFit
            smooth: true
        }

        FileGlyph {
            visible: root.iconFile.length === 0 || customIcon.status === Image.Error
            anchors.horizontalCenter: parent.horizontalCenter
            y: 24
            width: 52
            height: 52
            kind: root.iconKind
        }

        Text {
            id: nameText
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            anchors.bottom: root.showDeleted ? deletedLabel.top : parent.bottom
            anchors.bottomMargin: root.showDeleted ? 4 : 14
            text: root.name
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            lineHeight: 1.15
        }

        Text {
            id: deletedLabel
            visible: root.showDeleted && root.deletedText.length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 10
            text: root.deletedText
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton

        onClicked: (event) => {
            if (event.button === Qt.RightButton) {
                root.rightClicked(event.x, event.y)
                return
            }
            root.clicked((event.modifiers & Qt.ControlModifier) !== 0,
                         (event.modifiers & Qt.ShiftModifier) !== 0)
        }
        onDoubleClicked: (event) => {
            if (event.button === Qt.LeftButton)
                root.doubleClicked((event.modifiers & Qt.ControlModifier) !== 0,
                                   (event.modifiers & Qt.ShiftModifier) !== 0)
        }
    }
}
