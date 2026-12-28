import QtQuick
import Tender

// Compact pill button used in flyouts and quick panels.
Rectangle {
    id: btn
    property string label: ""
    property bool primary: false
    signal clicked()

    width: btnLabel.implicitWidth + 32
    height: 36
    radius: Expressive.shapeFull
    color: primary
        ? (btnMouse.pressed ? Qt.darker(TenderTheme.accentColor, 1.15)
           : (btnMouse.hovered ? Qt.lighter(TenderTheme.accentColor, 1.08) : TenderTheme.accentColor))
        : (btnMouse.hovered
           ? Expressive.withAlpha(Expressive.content, btnMouse.pressed ? 0.2 : 0.14)
           : Expressive.withAlpha(Expressive.content, 0.08))
    scale: btnMouse.pressed ? 0.95 : (btnMouse.hovered ? 1.04 : 1.0)

    Behavior on color {
        ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
    }
    Behavior on scale {
        enabled: !TenderTheme.reducedMotion
        NumberAnimation { duration: btnMouse.pressed ? 90 : 170; easing.type: Easing.OutCubic }
    }

    TenderText {
        id: btnLabel
        anchors.centerIn: parent
        text: btn.label
        role: "labelLarge"
        color: btn.primary ? TenderTheme.accentInk : Expressive.content
    }

    StateLayer {
        id: btnMouse
        anchors.fill: parent
        radius: Expressive.shapeFull
        focusable: true
        hoverOpacity: 0
        pressOpacity: 0
        onClicked: btn.clicked()
    }
}
