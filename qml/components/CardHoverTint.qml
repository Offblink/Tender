import QtQuick
import Tender

Rectangle {
    id: hoverTint
property bool hovered: false
anchors.fill: parent
radius: parent.radius
color: Expressive.withAlpha(Expressive.content, 0.10)
border.width: 1.5
border.color: Expressive.withAlpha(Expressive.content, 0.38)
opacity: hovered ? 1 : 0

Behavior on opacity {
    NumberAnimation {
        duration: TenderTheme.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
        easing.type: Easing.OutCubic
    }
}
}
