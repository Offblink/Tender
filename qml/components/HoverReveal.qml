import QtQuick

// Aggregates hover state of a row and its reveal-on-hover child controls so
// the row stays highlighted while the pointer moves onto a child button
// (prevents the classic row -> button -> row flicker):
//   readonly property bool hovered: rowHover.hovered
//   HoverReveal { id: rowHover; targets: [rowMouse, pinButton, upButton] }
// Each target may expose `hovered` (IconButton/StateLayer) or `containsMouse`
// (plain MouseArea).
Item {
    id: root
    visible: false
    width: 0
    height: 0
    property var targets: []

    readonly property bool hovered: {
        var list = root.targets || []
        for (var i = 0; i < list.length; ++i) {
            var t = list[i]
            if (!t)
                continue
            if (t.hovered === true || t.containsMouse === true)
                return true
        }
        return false
    }
}
