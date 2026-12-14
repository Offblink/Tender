import QtQuick
import ElevenToEight

Rectangle {
    id: root
    property string title: ""
    property string subtitle: ""
    property string iconSource: ""
    property bool selected: false
    property bool onAccent: false
    property bool showIcon: true
    property bool showDivider: true
    signal clicked()

    height: 56
    radius: 0
    color: selected
        ? (onAccent ? Metro.paper : App.accentColor)
        : (mouse.containsMouse ? (onAccent ? Qt.rgba(1, 1, 1, 0.12) : Metro.hover) : "transparent")

    Behavior on color {
        ColorAnimation { duration: App.reducedMotion ? 1 : Metro.motion.quick }
    }

    Image {
        id: icon
        visible: root.showIcon && root.iconSource.length > 0
        source: root.iconSource
        width: 24
        height: 24
        fillMode: Image.PreserveAspectFit
        smooth: true
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
    }

    Text {
        id: titleText
        anchors.left: (root.showIcon && root.iconSource.length > 0) ? icon.right : parent.left
        anchors.leftMargin: (root.showIcon && root.iconSource.length > 0) ? 12 : 16
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: root.subtitle.length > 0 ? undefined : parent.verticalCenter
        anchors.top: root.subtitle.length > 0 ? parent.top : undefined
        anchors.topMargin: root.subtitle.length > 0 ? 8 : 0
        text: root.title
        elide: Text.ElideRight
        color: root.selected
            ? (root.onAccent ? Metro.ink : App.onAccentColor)
            : (root.onAccent ? Metro.paper : Metro.ink)
        font.family: Metro.fontFamily
        font.pixelSize: Metro.type.body.size
        font.weight: Metro.type.body.weight
    }

    Text {
        visible: root.subtitle.length > 0
        anchors.left: titleText.left
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.top: titleText.bottom
        anchors.topMargin: 2
        text: root.subtitle
        elide: Text.ElideRight
        color: root.selected
            ? (root.onAccent ? Metro.muted : App.onAccentColor)
            : (root.onAccent ? Metro.paper : Metro.muted)
        opacity: root.onAccent && !root.selected ? 0.75 : 1.0
        font.family: Metro.fontFamily
        font.pixelSize: Metro.type.caption.size
        font.weight: Metro.type.caption.weight
    }

    Rectangle {
        visible: root.showDivider && !root.selected
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: root.onAccent ? Qt.rgba(1, 1, 1, 0.25) : Metro.line
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: root.clicked()
    }
}
