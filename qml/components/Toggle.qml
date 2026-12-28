import QtQuick
import Tender

Item {
    id: root
    property bool checked: false
    property bool dark: false
    signal toggled(bool checked)

    implicitWidth: 52
    implicitHeight: 32

    Rectangle {
        id: track
        anchors.fill: parent
        radius: Expressive.shapeFull
        color: root.checked
            ? (toggleMouse.containsMouse ? Qt.lighter(TenderTheme.accentColor, 1.08) : TenderTheme.accentColor)
            : (root.dark
               ? (toggleMouse.containsMouse ? Expressive.surfaceContainerHigh : Expressive.surfaceContainerHighest)
               : (toggleMouse.containsMouse ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerHighLight))
        border.width: root.checked ? 0 : 2
        border.color: toggleMouse.containsMouse
            ? TenderTheme.accentColor
            : (root.dark ? Expressive.outline : Expressive.outlineLight)

        Behavior on color {
            ColorAnimation { duration: TenderTheme.reducedMotion ? 1 : Expressive.motionExpressiveDefaultEffects }
        }
        Behavior on border.color {
            ColorAnimation { duration: TenderTheme.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
        }
    }

    Rectangle {
        id: knob
        width: root.checked ? 24 : 16
        height: width
        y: (root.height - height) / 2
        x: root.checked ? root.width - width - 4 : 8
        radius: Expressive.shapeFull
        color: root.checked ? TenderTheme.accentInk : (root.dark ? Expressive.contentVariant : Expressive.outlineLight)
        scale: toggleMouse.containsMouse ? (toggleMouse.pressed ? 1.06 : 1.18) : 1.0

        Behavior on scale {
            enabled: !TenderTheme.reducedMotion
            NumberAnimation {
                duration: toggleMouse.pressed ? 90 : 180
                easing.type: Easing.OutBack
                easing.overshoot: 1.12
            }
        }
        Behavior on x {
            NumberAnimation {
                duration: TenderTheme.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Expressive.curveMain
            }
        }
        Behavior on width {
            NumberAnimation {
                duration: TenderTheme.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Expressive.curveMain
            }
        }
    }

    MouseArea {
        id: toggleMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.toggled(!root.checked)
    }
}
