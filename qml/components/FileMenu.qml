import QtQuick
import QtQuick.Window
import Tender

// M3 Expressive menu shared by the context menu, its submenu and the toolbar
// sort dropdown. Fade + scale in from the anchor point; fade out before hiding.
// The root fills its overlay parent and the visible card + submenu are children
// inside those bounds, so the submenu can extend past the card and still
// receive mouse/hover events.
// Keyboard: Up/Down move, Right opens a submenu, Left closes it, Enter runs,
// Escape closes.
Item {
    id: root
    property var items: []
    property bool open: false
    property bool closing: false
    property real anchorX: 0
    property real anchorY: 0
    property real menuWidth: 264
    property real pad: 8
    property real submenuWidth: 220

    property int activeIndex: -1
    property int submenuOwner: -1
    property int activeSubIndex: -1
    property int hoverOwner: -1
    property bool keyboardMode: false

    readonly property int highlightIndex: activeIndex
    readonly property real cardH: column.implicitHeight + pad * 2
    readonly property real cardX: Math.max(8, Math.min(anchorX, width - menuWidth - 8))
    readonly property real cardY: Math.max(8, Math.min(anchorY, height - cardH - 8))
    readonly property bool shown: open || closing
    readonly property bool submenuPointerInside: subMenu.pointerInside

    signal triggered(string id)

    function listHeight(list) {
        var h = 0
        var n = list ? list.length : 0
        for (var i = 0; i < n; ++i) {
            var it = list[i]
            h += (it && it.separator ? 9 : 34)
            if (i < n - 1)
                h += 2
        }
        return h
    }

    function rowTop(index) {
        var y = 0
        for (var i = 0; i < index && i < items.length; ++i) {
            var it = items[i]
            y += (it && it.separator ? 9 : 34) + column.spacing
        }
        return y
    }

    function findNext(list, from, delta) {
        var n = list ? list.length : 0
        if (n <= 0)
            return -1
        var i = from
        for (var step = 0; step < n; ++step) {
            if (from < 0)
                i = delta > 0 ? step : (n - 1 - step)
            else {
                i = i + delta
                if (i < 0)
                    i = n - 1
                if (i >= n)
                    i = 0
            }
            var it = list[i]
            if (it && !it.separator && it.enabled !== false)
                return i
        }
        return -1
    }

    function resetKeyboard() {
        activeIndex = -1
        submenuOwner = -1
        activeSubIndex = -1
        hoverOwner = -1
        keyboardMode = false
    }

    function show(x, y) {
        anchorX = x
        anchorY = y
        closeTimer.stop()
        closing = true
        open = true
        resetKeyboard()
        activeIndex = findNext(items, -1, 1)
        Qt.callLater(function() { root.forceActiveFocus() })
    }

    function close() {
        if (!open && !closing)
            return
        open = false
        resetKeyboard()
        if (App.reducedMotion)
            closing = false
        else
            closeTimer.restart()
    }

    function openSubmenuAt(index) {
        var it = items[index]
        if (!it || !it.submenu || it.submenu.length === 0) {
            subMenu.close()
            return
        }
        subMenu.items = it.submenu
        var px = root.cardX + root.menuWidth - 4
        var py = root.cardY + root.rowTop(index) + 2
        var subW = root.submenuWidth
        var subH = root.pad * 2 + root.listHeight(it.submenu)
        if (px + subW > root.width - 6)
            px = root.cardX - subW - 4
        if (py + subH > root.height - 6)
            py = Math.max(6, root.height - subH - 6)
        if (px < 6)
            px = 6
        if (py < 6)
            py = 6
        subMenu.show(px, py)
    }

    function openSubmenu(index) {
        var it = items[index]
        if (!it || !it.submenu || it.submenu.length === 0)
            return
        activeIndex = index
        submenuOwner = index
        activeSubIndex = keyboardMode ? findNext(it.submenu, -1, 1) : -1
        openSubmenuAt(index)
    }

    function closeSubmenu() {
        submenuOwner = -1
        activeSubIndex = -1
        subMenu.close()
    }

    function activateIndex(index) {
        var it = items[index]
        if (!it || it.separator || it.enabled === false)
            return
        if (it.submenu && it.submenu.length > 0) {
            openSubmenu(index)
            return
        }
        var id = it.id !== undefined ? it.id : ""
        close()
        triggered(id)
    }

    function activateSubIndex(owner, subIndex) {
        var it = items[owner]
        if (!it || !it.submenu)
            return
        var sub = it.submenu[subIndex]
        if (!sub || sub.separator || sub.enabled === false)
            return
        var id = sub.id !== undefined ? sub.id : ""
        close()
        triggered(id)
    }

    function handleKey(event) {
        if (event.key === Qt.Key_Down) {
            keyboardMode = true
            if (submenuOwner >= 0 && activeIndex >= 0 && items[activeIndex]
                    && items[activeIndex].submenu) {
                activeSubIndex = findNext(items[activeIndex].submenu, activeSubIndex, 1)
            } else {
                closeSubmenu()
                activeIndex = findNext(items, activeIndex, 1)
            }
            return true
        }
        if (event.key === Qt.Key_Up) {
            keyboardMode = true
            if (submenuOwner >= 0 && activeIndex >= 0 && items[activeIndex]
                    && items[activeIndex].submenu) {
                activeSubIndex = findNext(items[activeIndex].submenu, activeSubIndex, -1)
            } else {
                closeSubmenu()
                activeIndex = findNext(items, activeIndex, -1)
            }
            return true
        }
        if (event.key === Qt.Key_Right) {
            keyboardMode = true
            if (activeIndex >= 0)
                openSubmenu(activeIndex)
            return true
        }
        if (event.key === Qt.Key_Left) {
            if (submenuOwner >= 0)
                closeSubmenu()
            return true
        }
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            keyboardMode = true
            if (submenuOwner >= 0) {
                if (activeSubIndex >= 0)
                    activateSubIndex(submenuOwner, activeSubIndex)
            } else if (activeIndex >= 0) {
                activateIndex(activeIndex)
            }
            return true
        }
        if (event.key === Qt.Key_Escape) {
            if (submenuOwner >= 0)
                closeSubmenu()
            else
                close()
            return true
        }
        return false
    }

    width: parent ? parent.width : menuWidth
    height: parent ? parent.height : cardH
    visible: shown
    focus: true
    Keys.onPressed: (event) => {
        if (!root.open)
            return
        if (root.handleKey(event))
            event.accepted = true
    }

    onSubmenuOwnerChanged: {
        if (submenuOwner >= 0)
            openSubmenuAt(submenuOwner)
        else
            subMenu.close()
    }

    Timer {
        id: closeTimer
        interval: 120
        onTriggered: {
            if (!root.open)
                root.closing = false
        }
    }

    // ---------------- main menu card ----------------
    Item {
        id: card
        x: root.cardX
        y: root.cardY
        width: root.menuWidth
        height: root.cardH
        opacity: root.open ? 1 : 0
        scale: root.open ? 1 : 0.96
        transformOrigin: Item.TopLeft
        transform: Translate { y: root.open ? 0 : -5 }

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

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeMd
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
        }

        Column {
            id: column
            x: root.pad
            y: root.pad
            width: root.menuWidth - root.pad * 2
            spacing: 2

            Repeater {
                model: root.items
                delegate: Item {
                    id: row
                    property var item: modelData
                    property int rowIndex: index
                    readonly property bool hasSubmenu: !!(item && item.submenu && item.submenu.length > 0)
                    readonly property bool rowHovered: rowHover.hovered
                    readonly property bool subHovered: root.submenuPointerInside
                    readonly property bool isActive: root.highlightIndex === row.rowIndex || rowHovered
                    width: column.width
                    height: item && item.separator ? 9 : 34

                    HoverHandler {
                        id: rowHover
                        onHoveredChanged: {
                            if (hovered) {
                                root.keyboardMode = false
                                root.hoverOwner = row.rowIndex
                                root.activeIndex = row.rowIndex
                                if (row.hasSubmenu)
                                    root.openSubmenu(row.rowIndex)
                                subCloseTimer.stop()
                            } else if (!row.subHovered) {
                                subCloseTimer.restart()
                            }
                        }
                    }

                    onSubHoveredChanged: {
                        if (root.submenuOwner === row.rowIndex && !subHovered && !rowHovered)
                            subCloseTimer.restart()
                    }

                    Connections {
                        target: root
                        function onHoverOwnerChanged() {
                            if (root.hoverOwner !== row.rowIndex && root.submenuOwner !== row.rowIndex
                                    && root.hoverOwner >= 0) {
                                if (!row.subHovered && !root.keyboardMode)
                                    subCloseTimer.restart()
                            }
                        }
                        function onKeyboardModeChanged() {
                            if (root.keyboardMode)
                                subCloseTimer.stop()
                        }
                    }

                    Timer {
                        id: subCloseTimer
                        interval: 150
                        onTriggered: {
                            if (!row.rowHovered && !row.subHovered && !root.keyboardMode
                                    && root.submenuOwner === row.rowIndex)
                                root.closeSubmenu()
                        }
                    }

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
                            id: checkMark
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            width: 18
                            text: row.item && row.item.checked ? "\u2713" : ""
                            color: App.accentColor
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                        }

                        Text {
                            id: labelText
                            anchors.left: checkMark.right
                            anchors.right: arrowText.left
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: row.item && row.item.label !== undefined ? row.item.label : ""
                            elide: Text.ElideRight
                            color: row.item && row.item.checked ? App.accentColor : Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: row.item && row.item.checked ? 600 : 400
                        }

                        Text {
                            id: arrowText
                            anchors.right: shortcutText.left
                            anchors.rightMargin: 6
                            anchors.verticalCenter: parent.verticalCenter
                            visible: row.hasSubmenu
                            text: "›"
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: 14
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
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: row.item && !row.item.separator && row.item.enabled !== false
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                if (row.hasSubmenu)
                                    root.openSubmenu(row.rowIndex)
                                else
                                    root.activateIndex(row.rowIndex)
                            }
                        }
                    }
                }
            }
        }
    }

    // ---------------- submenu (sibling layer, inside root bounds) ----------------
    FileSubMenu {
        id: subMenu
        menuWidth: root.submenuWidth
        highlightIndex: root.submenuOwner >= 0 ? root.activeSubIndex : -1
        onTriggered: (id) => {
            root.close()
            root.triggered(id)
        }
    }
}
