import QtQuick
import Tender

// Desktop icon card (96x108 slot): 48px icon (real Shell icon / thumbnail when
// available, else self-drawn FileGlyph), two-line white name with dark shadow,
// accent hover/selected/drop states matching the Start screen cards.
Item {
    id: root
    property string name: ""
    property string path: ""
    property string fileName: ""
    property string iconKind: "file"
    property string iconKey: ""
    property bool selected: false
    property bool cut: false
    property bool isDir: false
    property bool isDirShortcut: false
    property bool isLnk: false
    property bool isRecycle: false
    property bool renaming: false
    property bool dragging: false
    property bool dragActive: false
    property bool dropHighlight: false
    property bool dragged: false
    property string initialEditText: ""
    property string editText: ""
    property bool hovered: hover.hovered

    signal clicked(bool ctrl, bool shift, bool onName)
    signal doubleClicked(bool ctrl, bool shift)
    signal rightClicked(real gx, real gy)
    signal nameClicked(bool ctrl, bool shift)
    signal pressedAt(real gx, real gy, int modifiers)
    signal movedTo(real gx, real gy, int modifiers)
    signal releasedAt(int modifiers)
    signal hoverEntered(real gx, real gy)
    signal hoverMoved(real gx, real gy)
    signal hoverExited()
    signal renameCommitted(string text)
    signal renameCancelled()
    signal droppedPaths(var paths, string action)
    signal dragHover(int proposedAction)
    signal dragExited()

    width: 96
    height: 108
    scale: dragging ? 1.0 : (mouse.pressed ? 0.96 : (hovered ? 1.025 : 1.0))
    z: dragging ? 20 : 0
    opacity: cut ? 0.55 : 1.0

    Behavior on opacity {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
        }
    }

    HoverHandler {
        id: hover
        onHoveredChanged: {
            if (hovered) {
                var p = hover.point.scenePosition
                root.hoverEntered(p.x, p.y)
            } else {
                root.hoverExited()
            }
        }
        onPointChanged: {
            if (hovered) {
                var p = hover.point.scenePosition
                root.hoverMoved(p.x, p.y)
            }
        }
    }

    Behavior on scale {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : (mouse.pressed ? 120 : 200)
            easing.type: Easing.OutBack
            easing.overshoot: mouse.pressed ? 1.04 : 1.08
        }
    }

    onRenamingChanged: {
        if (renaming) {
            var init = root.isLnk ? root.name
                                  : (root.fileName.length > 0 ? root.fileName : root.name)
            editText = init
            renameInput.forceActiveFocus()
            var len = baseNameLength(init)
            Qt.callLater(function() {
                if (root.renaming)
                    renameInput.select(0, len)
            })
        } else {
            renameInput.focus = false
        }
    }

    function baseNameLength(full) {
        if (root.isDir)
            return full.length
        var lower = full.toLowerCase()
        if (lower.endsWith(".lnk"))
            return Math.max(0, full.length - 4)
        var dot = full.lastIndexOf(".")
        return dot > 0 ? dot : full.length
    }

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeLgInc
        color: root.selected
            ? Expressive.withAlpha(App.accentColor, 0.22)
            : (root.dropHighlight
               ? Expressive.withAlpha(App.accentColor, 0.20)
               : (root.hovered
                  ? Expressive.withAlpha(App.accentColor, 0.12) : "transparent"))
        border.width: (root.selected || root.dropHighlight) ? 2 : (root.hovered ? 1 : 0)
        border.color: (root.selected || root.dropHighlight)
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

        Image {
            id: realIcon
            visible: root.iconKey.length > 0 && status !== Image.Error
            anchors.horizontalCenter: parent.horizontalCenter
            y: 16
            width: 48
            height: 48
            source: root.iconKey.length > 0 ? "image://icon/" + root.iconKey : ""
            sourceSize.width: 256
            sourceSize.height: 256
            fillMode: Image.PreserveAspectFit
            smooth: true
            asynchronous: true
            cache: true
        }

        FileGlyph {
            visible: !realIcon.visible
            anchors.horizontalCenter: parent.horizontalCenter
            y: 16
            width: 48
            height: 48
            kind: root.iconKind
        }

        // Shortcut corner badge (bottom-left of the 48px icon).
        Rectangle {
            visible: root.isLnk
            x: parent.width / 2 - 26
            y: 50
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
            anchors.leftMargin: 4
            anchors.rightMargin: 4
            anchors.top: parent.top
            anchors.topMargin: 68
            height: 34
            text: root.name
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignTop
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            color: "#FFFFFF"
            // Qt 6.8 QQuickText has no Text.Shadow style; a thin dark outline
            // gives the same wallpaper readability without QML warnings.
            style: Text.Outline
            styleColor: Qt.rgba(0, 0, 0, 0.45)
            font.family: Expressive.fontFamily
            font.pixelSize: 12
            font.weight: 500
            lineHeight: 1.1
        }

        Rectangle {
            visible: root.renaming
            x: 4
            y: 68
            width: root.width - 8
            height: 34
            radius: 8
            color: Expressive.surfaceContainerHighest
            border.width: 1.5
            border.color: App.accentColor

            TextInput {
                id: renameInput
                anchors.fill: parent
                anchors.margins: 3
                horizontalAlignment: TextInput.AlignHCenter
                verticalAlignment: TextInput.AlignVCenter
                color: Expressive.content
                selectionColor: Expressive.withAlpha(App.accentColor, 0.35)
                selectedTextColor: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 12
                clip: true
                selectByMouse: true
                text: root.editText
                onTextEdited: root.editText = text
                Keys.onReturnPressed: root.renameCommitted(root.editText)
                Keys.onEnterPressed: root.renameCommitted(root.editText)
                Keys.onEscapePressed: root.renameCancelled()
                onActiveFocusChanged: {
                    if (!activeFocus && root.renaming)
                        root.renameCommitted(root.editText)
                }
            }
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        enabled: !root.renaming

        onPressed: (event) => {
            root.dragged = false
            var g = mapToItem(null, event.x, event.y)
            root.pressGx = g.x
            root.pressGy = g.y
            if (event.button === Qt.RightButton) {
                root.rightClicked(g.x, g.y)
                return
            }
            root.pressedAt(g.x, g.y, event.modifiers)
        }
        onPositionChanged: (event) => {
            if (!pressed)
                return
            var g = mapToItem(null, event.x, event.y)
            if (!root.dragged && (Math.abs(g.x - root.pressGx) > 5 || Math.abs(g.y - root.pressGy) > 5))
                root.dragged = true
            root.movedTo(g.x, g.y, event.modifiers)
        }
        onReleased: (event) => {
            root.releasedAt(event.modifiers)
        }
        onClicked: (event) => {
            if (event.button === Qt.RightButton)
                return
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
            if (event.button === Qt.LeftButton)
                root.doubleClicked((event.modifiers & Qt.ControlModifier) !== 0,
                                   (event.modifiers & Qt.ShiftModifier) !== 0)
        }
    }

    property real pressGx: 0
    property real pressGy: 0

    DropArea {
        anchors.fill: parent
        enabled: root.isDir || root.isDirShortcut
        onEntered: (drag) => {
            root.dropHighlight = true
            root.dragHover(drag.proposedAction)
        }
        onPositionChanged: (drag) => root.dragHover(drag.proposedAction)
        onExited: {
            root.dropHighlight = false
            root.dragExited()
        }
        onDropped: (drop) => {
            root.dropHighlight = false
            root.dragExited()
            var paths = []
            if (drop.hasUrls) {
                for (var i = 0; i < drop.urls.length; ++i) {
                    var p = Desktop.localPathFromUrl(String(drop.urls[i]))
                    if (p.length > 0 && paths.indexOf(p) < 0)
                        paths.push(p)
                }
            }
            if (paths.length === 0)
                return
            var action = drop.proposedAction === Qt.CopyAction
                ? "copy"
                : (drop.proposedAction === Qt.LinkAction ? "link" : "move")
            drop.acceptProposedAction()
            root.droppedPaths(paths, action)
        }
    }
}
