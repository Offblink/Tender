import QtQuick
import Tender

// Loading placeholder block with a gentle opacity pulse.
Rectangle {
    id: root
    property real lowOpacity: 0.35
    radius: Expressive.shapeMd
    color: Expressive.surfaceContainerHigh
    opacity: 0.75

    SequentialAnimation on opacity {
        running: !TenderTheme.reducedMotion
        loops: Animation.Infinite
        NumberAnimation { to: root.lowOpacity; duration: 900; easing.type: Easing.InOutQuad }
        NumberAnimation { to: 0.85; duration: 900; easing.type: Easing.InOutQuad }
    }
}
