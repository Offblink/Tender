import QtQuick
import Tender

// One-level submenu panel for FileMenu (same M3 Expressive card + fade/scale).
// Kept as its own file because QML forbids a component instantiating itself.
// §23.2: capped height + in-menu scrolling for long Shell submenus.
Item {
    id: root
    property var items: []
    property bool open: false
    property bool closing: false
    property real anchorX: 0
    property real anchorY: 0
    property real menuWidth: 220
    property real pad: 8
    property real maxHeight: 400
    property real bottomInset: 0
    property int highlightIndex: -1
    property int hoverIndex: -1

    readonly property bool shown: open || closing
    readonly property bool pointerInside: selfHover.hovered
    readonly property real contentHeight: column.implicitHeight
    readonly property real listH: Math.min(contentHeight, Math.max(0, Math.min(maxHeight, (parent ? parent.height : maxHeight + 16) - bottomInset - 16) - pad * 2))
    readonly property real cardH: listH + pad * 2

    signal triggered(string id)

    function rowHeight(index) {
        var it = items[index]
        return it && it.separator ? 9 : 34
    }

    function rowTop(index) {
        var y = 0
        for (var i = 0; i < index && i < items.length; ++i)
            y += rowHeight(i) + column.spacing
        return y
    }

    function ensureVisible(index) {
        if (index < 0 || index >= items.length)
            return
        var top = rowTop(index)
        var h = rowHeight(index)
        var viewH = flick.height
        if (top < flick.contentY)
            flick.contentY = top
        else if (top + h > flick.contentY + viewH)
            flick.contentY = Math.min(Math.max(0, flick.contentHeight - viewH), top + h - viewH)
    }

    onHighlightIndexChanged: Qt.callLater(function() { root.ensureVisible(root.highlightIndex) })

    function show(x, y) {
        anchorX = x
        anchorY = y
        closeTimer.stop()
        closing = true
        open = true
        flick.contentY = 0
        hoverIndex = -1
    }

    function close() {
        if (!open && !closing)
            return
        open = false
        hoverIndex = -1
        if (App.reducedMotion)
            closing = false
        else
            closeTimer.restart()
    }

    width: menuWidth
    height: cardH
    visible: shown
    x: anchorX
    y: anchorY
    z: 5
    opacity: open ? 1 : 0
    scale: open ? 1 : 0.96
    transformOrigin: Item.TopLeft
    transform: Translate { y: root.open ? 0 : -5 }

    HoverHandler {
        id: selfHover
    }

    Behavior on opacity {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : (root.open ? 160 : 110)
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
    }
    Behavior on scale {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : (root.open ? 170 : 110)
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
    }

    Timer {
        id: closeTimer
        interval: 120
        onTriggered: {
            if (!root.open)
                root.closing = false
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeMd
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
    }

    Flickable {
        id: flick
        x: root.pad
        y: root.pad
        width: root.menuWidth - root.pad * 2
        height: root.listH
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: column
            width: flick.width
            spacing: 2

            Repeater {
                model: root.items
                delegate: Item {
                    id: row
                    property var item: modelData
                    readonly property bool isActive: root.highlightIndex === index || root.hoverIndex === index
                    width: column.width
                    height: item && item.separator ? 9 : 34

                    Rectangle {
                        visible: !!(row.item && row.item.separator)
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        height: 1
                        color: Expressive.outlineVariant
                    }

                    Rectangle {
                        visible: row.item && !row.item.separator
                        anchors.fill: parent
                        radius: Expressive.shapeSm
                        color: row.isActive && row.item.enabled !== false
                            ? Expressive.withAlpha(App.accentColor, 0.18)
                            : "transparent"
                        opacity: row.item && row.item.enabled === false ? 0.4 : 1.0

                        Behavior on color {
                            ColorAnimation {
                                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                            }
                        }

                        Text {
                            anchors.left: parent.left
                            anchors.leftMargin: 12
                            anchors.right: shortcutText.left
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.item && row.item.label !== undefined ? row.item.label : ""
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: row.isActive ? 600 : 400
                        }

                        Text {
                            id: shortcutText
                            anchors.right: parent.right
                            anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.item && row.item.shortcut !== undefined ? row.item.shortcut : ""
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }

                        MouseArea {
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: row.item && !row.item.separator && row.item.enabled !== false
                            cursorShape: Qt.PointingHandCursor
                            onEntered: root.hoverIndex = index
                            onExited: {
                                if (root.hoverIndex === index)
                                    root.hoverIndex = -1
                            }
                            onClicked: {
                                var id = row.item && row.item.id !== undefined ? row.item.id : ""
                                root.close()
                                root.triggered(id)
                            }
                        }
                    }
                }
            }
        }
    }

    ScrollBar {
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.top: flick.top
        anchors.bottom: flick.bottom
        target: flick
        active: flick.contentHeight > flick.height + 0.5
    }
}
