import QtQuick
import Tender

// One row inside a menu surface (FileMenu, FileSubMenu, tray context menu).
// Handles separator rows, optional check column, submenu arrow, shortcut and
// value text, disabled state and hover/keyboard highlight.
Item {
    id: root
    property var item: ({})
    property bool active: false
    property bool showCheck: false
    property bool showArrow: false
    property bool showShortcut: true
    property bool showValue: false
    property string valueText: ""
    property string textRole: "bodyMedium"
    property real rowHeight: 34
    property real labelMargin: 12
    property real rightMargin: 10
    property real menuRowRadius: Expressive.shapeSm
    property bool boldWhenChecked: false
    property bool boldWhenActive: false
    property bool translateOnHover: false
    property color tintColor: TenderTheme.accentColor
    property real hoverOpacity: 0.18
    property real pressOpacity: 0.18
    property color labelColor: Expressive.content
    property color checkedColor: TenderTheme.accentColor
    property color valueColor: Expressive.contentVariant

    signal activated()

    readonly property bool separator: !!(item && item.separator)
    readonly property bool disabled: !!(item && (item.enabled === false || item.disabled === true))
    readonly property bool hasSubmenu: !!(item && item.submenu && item.submenu.length > 0)
    readonly property bool checked: !!(item && item.checked)
    readonly property bool hovered: rowMouse.containsMouse

    width: parent ? parent.width : 0
    height: separator ? 9 : rowHeight
    opacity: disabled ? 0.4 : 1.0

    Rectangle {
        visible: root.separator
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width
        height: 1
        color: Expressive.outlineVariant
    }

    Rectangle {
        id: bg
        visible: !root.separator
        anchors.fill: parent
        radius: root.menuRowRadius
        color: {
            if (root.disabled)
                return "transparent"
            if (rowMouse.pressed)
                return Expressive.withAlpha(root.tintColor, root.pressOpacity)
            if (root.active || rowMouse.containsMouse)
                return Expressive.withAlpha(root.tintColor, root.hoverOpacity)
            return "transparent"
        }
        Behavior on color {
            ColorAnimation {
                duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects)
            }
        }
        transform: Translate {
            x: root.translateOnHover && rowMouse.containsMouse && !root.disabled ? 2 : 0
            Behavior on x {
                enabled: !TenderTheme.reducedMotion
                NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
            }
        }

        TenderText {
            id: checkMark
            visible: root.showCheck && !root.separator
            role: root.textRole
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: 18
            text: root.checked ? "\u2713" : ""
            color: root.checkedColor
        }

        TenderText {
            id: labelText
            visible: !root.separator
            role: root.textRole
            anchors.left: root.showCheck ? checkMark.right : parent.left
            anchors.leftMargin: root.showCheck ? 0 : root.labelMargin
            anchors.right: rightSide.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            text: root.item && root.item.label !== undefined ? root.item.label : ""
            elide: Text.ElideRight
            color: root.checked ? root.checkedColor : root.labelColor
            font.weight: ((root.boldWhenChecked && root.checked)
                          || (root.boldWhenActive && root.active)) ? 600 : 400
        }

        Row {
            id: rightSide
            anchors.right: parent.right
            anchors.rightMargin: root.rightMargin
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            TenderText {
                role: "labelMedium"
                visible: root.showValue && root.valueText.length > 0
                anchors.verticalCenter: parent.verticalCenter
                text: root.valueText
                elide: Text.ElideRight
                color: root.valueColor
            }

            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.showArrow && root.hasSubmenu
                text: "›"
                color: root.valueColor
                font.family: Expressive.fontFamily
                font.pixelSize: 14
            }

            TenderText {
                role: "caption"
                visible: root.showShortcut
                anchors.verticalCenter: parent.verticalCenter
                text: root.item && root.item.shortcut !== undefined ? root.item.shortcut : ""
                color: root.valueColor
            }
        }
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: !root.separator && !root.disabled
        cursorShape: Qt.PointingHandCursor
        onClicked: root.activated()
    }
}
