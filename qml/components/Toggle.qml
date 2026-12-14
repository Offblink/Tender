import QtQuick
import ElevenToEight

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
            ? App.accentColor
            : (root.dark ? Expressive.surfaceContainerHighest : Expressive.surfaceContainerHighLight)
        border.width: root.checked ? 0 : 2
        border.color: root.dark ? Expressive.outline : Expressive.outlineLight

        Behavior on color {
            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveDefaultEffects }
        }
    }

    Rectangle {
        id: knob
        width: root.checked ? 24 : 16
        height: width
        y: (root.height - height) / 2
        x: root.checked ? root.width - width - 4 : 8
        radius: Expressive.shapeFull
        color: root.checked ? App.onAccentColor : (root.dark ? Expressive.contentVariant : Expressive.outlineLight)

        Behavior on x {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Expressive.curveMain
            }
        }
        Behavior on width {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Expressive.curveMain
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        onClicked: root.toggled(!root.checked)
    }
}
