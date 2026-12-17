import QtQuick
import Tender

Rectangle {
    id: root
    property string title: ""
    property string subtitle: ""
    property string iconSource: ""
    property string glyph: ""
    property bool selected: false
    property bool onAccent: false
    property bool showIcon: true
    property bool showDivider: true
    signal clicked()
    signal rightClicked(real globalX, real globalY)

    height: 56
    radius: Expressive.shapeMd
    color: selected
        ? App.accentColor
        : (mouse.containsMouse
           ? Expressive.withAlpha(root.onAccent ? Expressive.content : Expressive.contentLight, 0.08)
           : "transparent")

    Behavior on color {
        ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
    }

    Image {
        id: icon
        visible: root.showIcon && root.iconSource.length > 0 && root.glyph.length === 0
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
        id: glyphText
        visible: root.glyph.length > 0
        anchors.left: parent.left
        anchors.leftMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 24
        horizontalAlignment: Text.AlignHCenter
        text: root.glyph
        color: root.selected
            ? App.onAccentColor
            : (root.onAccent ? Expressive.content : Expressive.contentLight)
        font.family: "Segoe MDL2 Assets"
        font.pixelSize: 20
    }

    Text {
        id: titleText
        anchors.left: root.glyph.length > 0
            ? glyphText.right
            : ((root.showIcon && root.iconSource.length > 0) ? icon.right : parent.left)
        anchors.leftMargin: (root.glyph.length > 0 || (root.showIcon && root.iconSource.length > 0)) ? 12 : 16
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: root.subtitle.length > 0 ? undefined : parent.verticalCenter
        anchors.top: root.subtitle.length > 0 ? parent.top : undefined
        anchors.topMargin: root.subtitle.length > 0 ? 8 : 0
        text: root.title
        elide: Text.ElideRight
        color: root.selected
            ? App.onAccentColor
            : (root.onAccent ? Expressive.content : Expressive.contentLight)
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.body.size
        font.weight: Expressive.type.body.weight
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
            ? App.onAccentColor
            : (root.onAccent ? Expressive.contentVariant : Expressive.contentVariantLight)
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.caption.size
        font.weight: Expressive.type.caption.weight
    }

    Rectangle {
        visible: root.showDivider && !root.selected && !mouse.containsMouse
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.bottom: parent.bottom
        height: 1
        color: root.onAccent
            ? Expressive.withAlpha(Expressive.content, 0.12)
            : Expressive.outlineVariantLight
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: (event) => {
            if (event.button === Qt.RightButton) {
                var p = mouse.mapToGlobal(event.x, event.y)
                root.rightClicked(p.x, p.y)
            } else {
                root.clicked()
            }
        }
    }
}
