import QtQuick
import Tender

// Shared "预览" pill used by the file window and the file picker toolbars.
Rectangle {
    id: root
    property bool checked: false
    signal toggled()

    width: previewButtonRow.implicitWidth + 24
    height: 36
    radius: Expressive.shapeFull
    color: root.checked
        ? Expressive.withAlpha(App.accentColor, 0.20)
        : (previewButtonMouse.containsMouse
            ? Expressive.surfaceContainerHigh
            : Expressive.surfaceContainerLow)

    Behavior on color {
        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
    }

    Row {
        id: previewButtonRow
        anchors.centerIn: parent
        spacing: 6
        Text {
            text: "预览"
            color: root.checked
                ? Expressive.content : Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            font.weight: root.checked ? 600 : 500
        }
    }

    MouseArea {
        id: previewButtonMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.toggled()
    }
}
