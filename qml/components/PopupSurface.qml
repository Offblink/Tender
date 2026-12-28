import QtQuick
import Tender

// Shared glass card surface for top-level popup windows (flyout, tray menu,
// clipboard panel, notification center, charms, run window, unlock window,
// switcher, snap assist). Draws the card + optional glass top hairline; the
// popup's own content is declared inside it as usual.
Rectangle {
    id: root
    property bool hairline: true
    property real hairlineInset: 16

    radius: Expressive.shapeXl
    color: Expressive.glassRegularBg
    border.width: 1
    border.color: Expressive.glassBorder

    Rectangle {
        visible: root.hairline
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: root.hairlineInset
        anchors.rightMargin: root.hairlineInset
        anchors.topMargin: 1
        height: 1
        color: Expressive.glassHairline
        opacity: 0.6
    }
}
