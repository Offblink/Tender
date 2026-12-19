import QtQuick
import Tender

Item {
    id: root
    property var segments: []
    property string path: ""
    property bool editing: false
    property bool dropEnabled: true
    signal navigateRequested(string target)
    signal pathsDropped(var paths, string target, string action)
    signal dragTargetEntered(string name)
    signal dragTargetExited(string name)
    signal dragTargetMoved(string name, int proposedAction)
    implicitHeight: 40

    readonly property real sepWidth: 16
    readonly property bool overflowLeft: flick.contentWidth > flick.width + 0.5 && flick.contentX > 0.5
    readonly property bool overflowRight: flick.contentWidth > flick.width + 0.5 && flick.contentX + flick.width < flick.contentWidth - 0.5

    function startEdit() {
        input.text = root.path
        root.editing = true
        Qt.callLater(function() {
            if (root.editing) {
                input.forceActiveFocus()
                input.selectAll()
            }
        })
    }

    function stopEdit() {
        root.editing = false
        input.focus = false
    }

    function revealEnd() {
        flick.contentX = Math.max(0, flick.contentWidth - flick.width)
    }

    onSegmentsChanged: Qt.callLater(revealEnd)
    onWidthChanged: Qt.callLater(revealEnd)

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeFull
        color: bgHover.hovered && !root.editing
            ? Expressive.surfaceContainerHighest
            : Expressive.surfaceContainerLow
        border.width: root.editing ? 1.5 : 0
        border.color: App.accentColor
    }

    HoverHandler {
        id: bgHover
        cursorShape: Qt.PointingHandCursor
    }

    // Click on the empty area of the breadcrumb bar to edit the path.
    MouseArea {
        anchors.fill: parent
        enabled: !root.editing
        acceptedButtons: Qt.LeftButton
        onClicked: root.startEdit()
    }

    Flickable {
        id: flick
        visible: !root.editing
        anchors.fill: parent
        anchors.leftMargin: 26
        anchors.rightMargin: 34
        clip: true
        interactive: false
        contentWidth: crumbs.width
        contentHeight: height

        Row {
            id: crumbs
            height: flick.height
            spacing: 0
            width: implicitWidth
            Repeater {
                model: root.segments
                delegate: Item {
                    id: crumb
                    property var seg: modelData
                    property bool isLast: index === root.segments.length - 1
                    width: crumbLabel.implicitWidth + 20 + (crumb.isLast ? 0 : root.sepWidth)
                    height: flick.height

                    Rectangle {
                        width: crumbLabel.implicitWidth + 20
                        height: parent.height - 10
                        anchors.verticalCenter: parent.verticalCenter
                        radius: Expressive.shapeFull
                        color: crumbDrop.containsDrag
                            ? Expressive.withAlpha(App.accentColor, 0.28)
                            : (crumbMouse.containsMouse
                                ? Expressive.withAlpha(App.accentColor, 0.18)
                                : "transparent")
                        border.width: crumbDrop.containsDrag ? 2 : 0
                        border.color: App.accentColor
                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }
                    }
                    Text {
                        id: crumbLabel
                        anchors.verticalCenter: parent.verticalCenter
                        x: 10
                        text: crumb.seg ? crumb.seg.name : ""
                        color: crumb.isLast ? Expressive.content : Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        font.weight: crumb.isLast ? 600 : 400
                    }
                    Text {
                        visible: !crumb.isLast
                        anchors.right: parent.right
                        anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        text: ">"
                        color: Expressive.outline
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }
                    MouseArea {
                        id: crumbMouse
                        width: parent.width - (crumb.isLast ? 0 : root.sepWidth)
                        height: parent.height
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (crumb.seg)
                                root.navigateRequested(crumb.seg.path)
                        }
                    }
                    DropArea {
                        id: crumbDrop
                        anchors.fill: parent
                        enabled: root.dropEnabled && !root.editing
                            && !!(crumb.seg && crumb.seg.path)
                        onEntered: (drag) => {
                            if (crumb.seg) {
                                root.dragTargetEntered(crumb.seg.name)
                                root.dragTargetMoved(crumb.seg.name, drag.proposedAction)
                            }
                        }
                        onPositionChanged: (drag) => {
                            if (crumb.seg)
                                root.dragTargetMoved(crumb.seg.name, drag.proposedAction)
                        }
                        onExited: {
                            if (crumb.seg)
                                root.dragTargetExited(crumb.seg.name)
                        }
                        onDropped: (drop) => {
                            var paths = []
                            if (drop.source && drop.source.dragPaths
                                    && drop.source.dragPaths.length > 0) {
                                paths = drop.source.dragPaths
                            } else if (drop.hasUrls) {
                                for (var i = 0; i < drop.urls.length; ++i) {
                                    var p = File.localPathFromUrl(String(drop.urls[i]))
                                    if (p.length > 0 && paths.indexOf(p) < 0)
                                        paths.push(p)
                                }
                            }
                            if (paths.length === 0 || !crumb.seg)
                                return
                            var act = "move"
                            if (drop.proposedAction === Qt.CopyAction)
                                act = "copy"
                            else if (drop.proposedAction === Qt.LinkAction)
                                act = "link"
                            drop.acceptProposedAction()
                            root.pathsDropped(paths, crumb.seg.path, act)
                        }
                    }
                }
            }
        }
        onContentWidthChanged: root.revealEnd()
    }

    // Left overflow indicator: click to reveal the root segments.
    Text {
        visible: !root.editing && root.overflowLeft
        anchors.left: parent.left
        anchors.leftMargin: 10
        anchors.verticalCenter: parent.verticalCenter
        text: "…"
        color: Expressive.contentVariant
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.bodyMedium.size
        MouseArea {
            anchors.fill: parent
            anchors.margins: -4
            cursorShape: Qt.PointingHandCursor
            onClicked: flick.contentX = 0
        }
    }

    TextInput {
        id: input
        visible: root.editing
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        verticalAlignment: TextInput.AlignVCenter
        color: Expressive.content
        selectionColor: App.accentColor
        selectedTextColor: App.onAccentColor
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.bodyMedium.size
        clip: true
        selectByMouse: true
        onAccepted: {
            var target = text
            root.editing = false
            input.focus = false
            root.navigateRequested(target)
        }
        Keys.onEscapePressed: (event) => {
            root.editing = false
            input.focus = false
            event.accepted = true
        }
        onActiveFocusChanged: {
            if (!activeFocus && root.editing)
                root.editing = false
        }
    }

    Item {
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 28
        visible: !root.editing
        Text {
            anchors.centerIn: parent
            text: "✎"
            color: editMouse.containsMouse ? App.accentColor : Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: 14
        }
        MouseArea {
            id: editMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: root.startEdit()
        }
    }
}
