import QtQuick
import Tender

// Camera preview / line-art smiley placeholder for face unlock & enrollment.
Item {
    id: root
    property real previewWidth: 96
    property real previewHeight: 72
    property real cornerRadius: 14
    property real iconSize: Math.min(previewWidth, previewHeight) * 0.46
    property color placeholderColor: Expressive.surfaceContainerHighest
    property color glyphColor: Expressive.contentVariant
    readonly property bool activeState: Lock.faceState === "starting"
        || Lock.faceState === "scanning" || Lock.faceState === "enrolling"
    readonly property bool previewState: activeState || Lock.faceState === "matched"
        || Lock.faceState === "mismatch" || Lock.faceState === "timeout"
    readonly property bool previewVisible: Lock.faceFrameTick > 0 && img.status === Image.Ready
        && previewState

    implicitWidth: previewWidth
    implicitHeight: previewHeight

    Rectangle {
        anchors.fill: parent
        radius: root.cornerRadius
        color: root.placeholderColor
        clip: true

        Image {
            id: img
            anchors.fill: parent
            source: (Lock.faceFrameTick > 0 && root.previewState)
                ? "image://face/preview?t=" + Lock.faceFrameTick : ""
            cache: false
            asynchronous: false
            fillMode: Image.PreserveAspectCrop
            visible: root.previewVisible
        }

        TenderGlyph {
            anchors.centerIn: parent
            width: root.iconSize
            height: root.iconSize
            visible: !root.previewVisible
            kind: "face"
            color: root.glyphColor
            accentColor: App.accentColor
            active: root.activeState
            hovered: root.activeState
        }

        // Small smiley badge over the live preview (same iconography as the placeholder).
        Rectangle {
            visible: root.previewVisible
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: 6
            width: 28
            height: 28
            radius: Expressive.shapeFull
            color: Expressive.withAlpha(Expressive.surfaceContainerLowest, 0.88)
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outline, 0.3)

            TenderGlyph {
                anchors.centerIn: parent
                width: 17
                height: 17
                kind: "face"
                color: Expressive.content
                accentColor: App.accentColor
                active: root.activeState
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: root.cornerRadius
        color: "transparent"
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outline, 0.35)
    }
}
