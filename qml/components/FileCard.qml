import QtQuick
import Tender

// Card for the file window grid, modeled after the StartScreen app tiles.
Item {
    id: root
    property string name: ""
    property string path: ""
    property string iconKind: "file"
    property string iconFile: ""
    property string iconKey: ""
    property bool isLnk: false
    property bool selected: false
    property bool hidden: false
    property bool cut: false
    property bool renaming: false
    property bool showDeleted: false
    property string deletedText: ""
    property bool revealPulse: false
    property bool dragEnabled: false
    property var dragPaths: []
    property bool dragging: false
    property bool dragged: false
    property real pressX: 0
    property real pressY: 0
    property bool ctrlPressed: false

    signal clicked(bool ctrl, bool shift, bool onName)
    signal dragStarting()
    signal dragRequested()
    signal nameClicked(bool ctrl, bool shift)
    signal doubleClicked(bool ctrl, bool shift)
    signal rightClicked(real localX, real localY)
    signal hoverEntered(real gx, real gy)
    signal hoverMoved(real gx, real gy)
    signal hoverExited()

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
            : (root.hovered
               ? Expressive.withAlpha(App.accentColor, 0.12)
               : Expressive.surfaceContainerLow)
        border.width: root.selected ? 2 : (root.hovered ? 1 : 0)
        border.color: root.selected
            ? App.accentColor
            : Expressive.withAlpha(App.accentColor, 0.50)

        Behavior on color {
            ColorAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
            }
        }
        Behavior on border.color {
            ColorAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
            }
        }

        readonly property int iconY: root.showDeleted ? 12 : 24
        readonly property int iconSize: root.showDeleted ? 44 : 52

        Image {
            id: customIcon
            visible: root.iconFile.length > 0 && status !== Image.Error
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.iconY
            width: parent.iconSize
            height: parent.iconSize
            source: root.iconFile
            sourceSize.width: 256
            sourceSize.height: 256
            fillMode: Image.PreserveAspectFit
            smooth: true
            asynchronous: true
            cache: true
        }

        // Associated application icon ("打开它的应用"): shown for files when
        // no custom .ico / thumbnail is active. Falls back to FileGlyph.
        Image {
            id: appIcon
            visible: root.iconFile.length === 0 && root.iconKey.length > 0
                     && status !== Image.Error
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.iconY
            width: parent.iconSize
            height: parent.iconSize
            source: root.iconKey.length > 0 ? "image://icon/" + root.iconKey : ""
            sourceSize.width: 256
            sourceSize.height: 256
            fillMode: Image.PreserveAspectFit
            smooth: true
            asynchronous: true
            cache: true
        }

        FileGlyph {
            visible: !customIcon.visible && !appIcon.visible
            anchors.horizontalCenter: parent.horizontalCenter
            y: parent.iconY
            width: parent.iconSize
            height: parent.iconSize
            kind: root.iconKind
        }

        // Shortcut corner badge (bottom-left of the icon).
        Rectangle {
            visible: root.isLnk
            x: parent.width / 2 - parent.iconSize / 2 - 3
            y: parent.iconY + parent.iconSize - 17
            width: 16
            height: 16
            radius: 8
            color: Expressive.withAlpha(Expressive.surfaceContainerHighest, 0.92)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.8)
            Text {
                anchors.centerIn: parent
                text: "↗"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 10
                font.weight: 700
            }
        }

        Text {
            id: nameText
            visible: !root.renaming
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.leftMargin: 10
            anchors.rightMargin: 10
            anchors.bottom: root.showDeleted ? deletedLabel.top : parent.bottom
            anchors.bottomMargin: root.showDeleted ? 2 : 14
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
            anchors.bottomMargin: 8
            text: root.deletedText
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }

        // Brief accent ring when "up"/breadcrumb/back reveals this item.
        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeLgInc
            color: "transparent"
            border.width: 2.5
            border.color: App.accentColor
            opacity: root.revealPulse ? 1 : 0
            visible: opacity > 0
            Behavior on opacity {
                enabled: !App.reducedMotion
                NumberAnimation { duration: 480; easing.type: Easing.OutCubic }
            }
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton

        onEntered: {
            var h = mapToItem(null, mouseX, mouseY)
            root.hoverEntered(h.x, h.y)
        }
        onExited: root.hoverExited()
        onPressed: (event) => {
            root.dragged = false
            root.pressX = event.x
            root.pressY = event.y
            root.ctrlPressed = (event.modifiers & Qt.ControlModifier) !== 0
        }
        onPositionChanged: (event) => {
            if (!pressed) {
                var h = mapToItem(null, event.x, event.y)
                root.hoverMoved(h.x, h.y)
                return
            }
            if (!root.dragEnabled || root.dragging || root.ctrlPressed)
                return
            if (Math.abs(event.x - root.pressX) > 6 || Math.abs(event.y - root.pressY) > 6) {
                root.dragged = true
                root.dragStarting()
                root.dragging = true
                root.dragRequested()
            }
        }
        onReleased: {
            if (root.dragging)
                root.dragging = false
        }
        onCanceled: {
            root.dragging = false
        }
        onClicked: (event) => {
            if (event.button === Qt.RightButton) {
                root.rightClicked(event.x, event.y)
                return
            }
            if (root.dragged) {
                root.dragged = false
                return
            }
            var ctrl = (event.modifiers & Qt.ControlModifier) !== 0
            var shift = (event.modifiers & Qt.ShiftModifier) !== 0
            var p = nameText.mapFromItem(mouse, event.x, event.y)
            var onName = p.x >= 0 && p.y >= 0 && p.x <= nameText.width && p.y <= nameText.height
            root.clicked(ctrl, shift, onName)
            if (onName)
                root.nameClicked(ctrl, shift)
        }
        onDoubleClicked: (event) => {
            if (event.button === Qt.LeftButton && !root.dragged)
                root.doubleClicked((event.modifiers & Qt.ControlModifier) !== 0,
                                   (event.modifiers & Qt.ShiftModifier) !== 0)
        }
    }
}
