import QtQuick
import Wag

/// Minimal vertical scrollbar for a Flickable (ListView inherits Flickable).
Item {
    id: root
    property var target: null
    property bool active: true
    property real minThumbHeight: 36

    readonly property bool needed: target !== null && target.contentHeight > target.height + 0.5
    visible: active && needed
    width: 12

    function scrollToThumbTop(top) {
        if (!target)
            return
        var maxThumb = height - thumb.height
        if (maxThumb <= 0)
            return
        var range = target.contentHeight - target.height
        if (range <= 0)
            return
        top = Math.max(0, Math.min(maxThumb, top))
        target.contentY = (top / maxThumb) * range
    }

    Rectangle {
        x: (parent.width - width) / 2
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 4
        radius: Expressive.shapeFull
        color: Expressive.withAlpha(Expressive.contentLight, 0.08)
    }

    Rectangle {
        id: thumb
        x: (parent.width - width) / 2
        width: 4
        radius: Expressive.shapeFull
        color: input.pressed || input.containsMouse
            ? App.accentColor
            : Expressive.withAlpha(Expressive.contentVariantLight, 0.55)

        height: {
            if (!root.target || root.target.contentHeight <= 0)
                return 0
            var ratio = Math.min(1, root.height / root.target.contentHeight)
            return Math.min(root.height, Math.max(root.minThumbHeight, root.height * ratio))
        }
        y: {
            if (!root.target)
                return 0
            var range = root.target.contentHeight - root.target.height
            if (range <= 0)
                return 0
            var maxY = Math.max(0, root.height - height)
            var ratio = Math.max(0, Math.min(1, root.target.contentY / range))
            return maxY * ratio
        }

        Behavior on color {
            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
        }
    }

    MouseArea {
        id: input
        anchors.fill: parent
        hoverEnabled: true
        property real grabOffset: 0

        function updateFromMouse(my) {
            root.scrollToThumbTop(my - grabOffset)
        }

        onPressed: (mouse) => {
            if (mouse.y >= thumb.y && mouse.y <= thumb.y + thumb.height) {
                grabOffset = mouse.y - thumb.y
            } else {
                grabOffset = thumb.height / 2
                updateFromMouse(mouse.y)
            }
        }
        onPositionChanged: (mouse) => {
            if (pressed)
                updateFromMouse(mouse.y)
        }
        onWheel: (wheel) => {
            if (!root.target)
                return
            var range = root.target.contentHeight - root.target.height
            if (range <= 0)
                return
            var delta = -wheel.angleDelta.y / 120 * 60
            root.target.contentY = Math.max(0, Math.min(range, root.target.contentY + delta))
            wheel.accepted = true
        }
    }
}
