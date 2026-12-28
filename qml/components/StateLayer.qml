import QtQuick
import Tender

// Shared interactive state layer for custom-drawn controls: hover / press tint,
// keyboard focus ring, mouse + Enter/Space activation and reduced-motion aware
// fades. Anchor it over the control's surface; it draws no content:
//   Rectangle { id: bg; ... }
//   StateLayer { id: layer; anchors.fill: parent; radius: bg.radius; onClicked: ... }
Item {
    id: layer

    property bool interactive: true
    property bool hoverEnabled: true
    property bool focusable: false
    property bool showFocusRing: focusable && activeFocus
    property real radius: 0
    property color tintColor: Expressive.content
    property real hoverOpacity: 0.08
    property real pressOpacity: 0.14
    property bool cursorPointer: true
    property bool rightButtonEnabled: false
    property int fadeDuration: TenderTheme.ms(Expressive.motionExpressiveFastEffects)

    readonly property bool hovered: mouse.containsMouse
    readonly property bool pressed: mouse.pressed
    readonly property bool focused: activeFocus

    signal clicked()
    signal rightClicked(real globalX, real globalY)

    focus: focusable
    activeFocusOnTab: focusable

    Keys.onReturnPressed: (event) => {
        if (layer.interactive && layer.enabled) {
            layer.clicked()
            event.accepted = true
        }
    }
    Keys.onEnterPressed: (event) => {
        if (layer.interactive && layer.enabled) {
            layer.clicked()
            event.accepted = true
        }
    }
    Keys.onSpacePressed: (event) => {
        if (layer.interactive && layer.enabled) {
            layer.clicked()
            event.accepted = true
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: layer.radius
        color: layer.interactive
            ? (layer.pressed
                ? Expressive.withAlpha(layer.tintColor, layer.pressOpacity)
                : (layer.hovered ? Expressive.withAlpha(layer.tintColor, layer.hoverOpacity) : "transparent"))
            : "transparent"
        Behavior on color {
            ColorAnimation { duration: layer.fadeDuration }
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: layer.radius
        color: "transparent"
        visible: layer.showFocusRing
        border.width: 2
        border.color: TenderTheme.accentColor
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: layer.interactive
        hoverEnabled: layer.hoverEnabled
        cursorShape: layer.cursorPointer ? Qt.PointingHandCursor : Qt.ArrowCursor
        acceptedButtons: layer.rightButtonEnabled ? (Qt.LeftButton | Qt.RightButton) : Qt.LeftButton
        onClicked: (m) => {
            if (m.button === Qt.RightButton && layer.rightButtonEnabled) {
                var p = layer.mapToItem(null, m.x, m.y)
                layer.rightClicked(p.x, p.y)
                return
            }
            layer.clicked()
        }
    }
}
