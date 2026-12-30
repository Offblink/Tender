import QtQuick
import Tender

// Collapsible preview sidebar shared by the file window (mode "explorer") and
// the file picker (icon/image/openFile/saveFile modes). Animates width and
// content opacity; callers anchor their main area to `left`.
Item {
    id: root
    property bool shown: false
    property var preview: ({})
    property string mode: "explorer"

    width: root.shown ? 249 : 0
    clip: true

    Behavior on width {
        enabled: !App.reducedMotion
        NumberAnimation {
            duration: Expressive.motionExpressiveFastSpatial
            easing.type: Easing.OutCubic
        }
    }

    Rectangle {
        id: divider
        width: root.width > 0.5 ? 1 : 0
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
    }

    Rectangle {
        id: panel
        anchors.left: divider.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: Expressive.surfaceContainerLow
        clip: true

        FilePreviewPane {
            anchors.left: parent.left
            anchors.leftMargin: 14
            anchors.top: parent.top
            anchors.topMargin: 14
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 14
            width: 220
            opacity: root.shown ? 1 : 0
            preview: root.preview
            mode: root.mode

            Behavior on opacity {
                enabled: !App.reducedMotion
                NumberAnimation {
                    duration: Expressive.motionExpressiveDefaultEffects
                    easing.type: Easing.OutCubic
                }
            }
        }
    }
}
