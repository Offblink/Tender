import QtQuick
import Tender

Item {
    id: sr
    property var host: null
    property var rowData: ({})
    property bool current: false
    property bool highlighted: false
    readonly property bool recycleRow: !!(rowData && rowData.path
        && String(rowData.path).toLowerCase() === "shell:recyclebinfolder")
    signal activated()
    signal rightClicked(real x, real y)
    height: 38

    Rectangle {
        x: 4
        y: 2
        width: parent.width - 8
        height: parent.height - 4
        radius: Expressive.shapeFull
        color: sr.current
            ? Expressive.withAlpha(App.accentColor, 0.22)
            : (srMouse.containsMouse
                ? Expressive.withAlpha(Expressive.content, 0.06)
                : "transparent")
        Behavior on color {
            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
        }
    }
    FileGlyph {
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        width: 18
        height: 18
        kind: sr.rowData && sr.rowData.iconKind ? sr.rowData.iconKind : "folder"
    }
    Text {
        anchors.left: parent.left
        anchors.leftMargin: 42
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        text: sr.rowData && sr.rowData.name ? sr.rowData.name : ""
        elide: Text.ElideRight
        color: sr.current ? Expressive.content : Expressive.contentVariant
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.bodyMedium.size
        font.weight: sr.current ? 600 : 400
    }
    MouseArea {
        id: srMouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: Qt.PointingHandCursor
        onClicked: (mouse) => {
            if (mouse.button === Qt.RightButton) {
                var p = srMouse.mapToItem(null, mouse.x, mouse.y)
                sr.rightClicked(p.x, p.y)
            } else {
                sr.activated()
            }
        }
    }
    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: Expressive.shapeFull
        color: "transparent"
        border.width: 2
        border.color: App.accentColor
        visible: srDrop.containsDrag
    }
    DropArea {
        id: srDrop
        anchors.fill: parent
        enabled: !!(sr.rowData && sr.rowData.path) && (!sr.current || sr.recycleRow)
        onEntered: (drag) => {
            if (sr.rowData)
                host.dragTargetLabel = sr.rowData.name
            if (sr.recycleRow)
                host.dragHintRecycle()
            else
                host.dragHintTarget(sr.rowData ? sr.rowData.name : "", drag.proposedAction)
        }
        onPositionChanged: (drag) => {
            if (sr.recycleRow)
                host.dragHintRecycle()
            else
                host.dragHintTarget(sr.rowData ? sr.rowData.name : "", drag.proposedAction)
        }
        onExited: {
            if (sr.rowData && host.dragTargetLabel === sr.rowData.name)
                host.dragTargetLabel = ""
            host.dragHintExited()
        }
        onDropped: (drop) => {
            if (sr.rowData && sr.rowData.path)
                host.acceptDrop(drop, sr.rowData.path, sr.recycleRow)
        }
    }
}
