import QtQuick
import Tender

// Face unlock / enrollment indicator. Camera frames stay internal to the
// recognizer: this only shows the line-art smiley and its activity state.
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
    readonly property bool matchedState: Lock.faceState === "matched"
    readonly property bool successState: Lock.faceState === "matched"
        || Lock.faceState === "done"

    implicitWidth: previewWidth
    implicitHeight: previewHeight

    Rectangle {
        anchors.fill: parent
        radius: root.cornerRadius
        color: root.placeholderColor
        border.width: 1
        border.color: root.successState
            ? Expressive.withAlpha(TenderTheme.accentColor, 0.75)
            : Expressive.withAlpha(Expressive.outline, 0.35)

        Behavior on border.color {
            ColorAnimation { duration: TenderTheme.reducedMotion ? 1 : 160 }
        }

        TenderGlyph {
            anchors.centerIn: parent
            width: root.iconSize
            height: root.iconSize
            kind: root.successState ? "check" : "face"
            color: root.successState ? TenderTheme.accentColor : root.glyphColor
            accentColor: TenderTheme.accentColor
            active: root.activeState && !root.successState
            hovered: root.activeState && !root.successState
        }
    }
}
