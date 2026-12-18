import QtQuick
import QtQuick.Window
import Tender

// M3 Expressive menu shared by the context menu, its submenus and the toolbar
// sort dropdown. Fade + scale in from the anchor point; fade out before hiding.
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

    property int activeIndex: -1
    property int submenuOwner: -1
    property int activeSubIndex: -1
    property int hoverOwner: -1
    property bool keyboardMode: false

    readonly property int highlightIndex: activeIndex
    readonly property bool pointerInside: selfHover.hovered

    signal triggered(string id)

    readonly property real cardH: column.implicitHeight + pad * 2
    readonly property bool shown: open || closing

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

    function openSubmenu(index) {
        var it = items[index]
        if (!it || !it.submenu || it.submenu.length === 0)
            return
        activeIndex = index
        submenuOwner = index
        activeSubIndex = keyboardMode ? findNext(it.submenu, -1, 1) : -1
    }

    function closeSubmenu() {
        submenuOwner = -1
        activeSubIndex = -1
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

    width: menuWidth
    height: cardH
    visible: shown
    x: Math.max(8, Math.min(anchorX, (parent ? parent.width : 0) - menuWidth - 8))
    y: Math.max(8, Math.min(anchorY, (parent ? parent.height : 0) - cardH - 8))
    opacity: open ? 1 : 0
    scale: open ? 1 : 0.96
    transformOrigin: Item.TopLeft
    transform: Translate { y: root.open ? 0 : -5 }
    focus: true
    Keys.onPressed: (event) => {
        if (!root.open)
            return
        if (root.handleKey(event))
            event.accepted = true
    }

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
                readonly property bool subHovered: subMenu.pointerInside
                readonly property bool subKbActive: root.submenuOwner === row.rowIndex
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

                function openSubmenuAt() {
                    const desired = row.mapToItem(null, row.width + root.pad - 4, -root.pad + 2)
                    const rowLeft = row.mapToItem(null, 0, 0)
                    const win = Window.window
                    const winW = win ? win.width : 0
                    const winH = win ? win.height : 0
                    const subW = subMenu.width
                    const subH = subMenu.cardH
                    let px = desired.x
                    let py = desired.y
                    if (winW > 0 && px + subW > winW - 6)
                        px = rowLeft.x - subW - 4
                    if (winH > 0 && py + subH > winH - 6)
                        py = Math.max(6, winH - subH - 6)
                    if (px < 6)
                        px = 6
                    if (py < 6)
                        py = 6
                    const local = row.mapFromItem(null, px, py)
                    subMenu.show(local.x, local.y)
                }

                onSubKbActiveChanged: {
                    if (row.subKbActive)
                        row.openSubmenuAt()
                    else
                        subMenu.close()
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

                FileSubMenu {
                    id: subMenu
                    menuWidth: 220
                    items: row.item && row.item.submenu ? row.item.submenu : []
                    highlightIndex: root.submenuOwner === row.rowIndex ? root.activeSubIndex : -1
                    onTriggered: (id) => {
                        root.close()
                        root.triggered(id)
                    }
                }
            }
        }
    }
}
