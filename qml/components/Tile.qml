import QtQuick
import ElevenToEight

Item {
    id: root
    property string tileSize: "small"   // small | wide | large
    property color tileColor: App.accentColor
    property color foreground: App.onAccentColor
    property string title: ""
    property string subtitle: ""
    property string glyph: ""
    property bool glyphIsIcon: false
    property string centerText: ""
    property string iconSource: ""
    property bool flipable: false
    property bool flipped: false
    property string backTitle: ""
    property string backText: ""
    property int badge: 0
    property bool selected: false
    property string badgeText: badge > 0 ? badge.toString() : ""

    signal clicked()

    width: tileSize === "small" ? Metro.grid.tile : Metro.grid.tileWide
    height: tileSize === "large" ? Metro.grid.tileLarge : Metro.grid.tile

    property real flipAngle: flipped ? 180 : 0

    Behavior on flipAngle {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : Metro.motion.flip
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Metro.curveMain
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: 0
        color: root.tileColor
        border.width: root.selected ? 3 : 0
        border.color: Metro.paper
    }

    Rectangle {
        visible: mouse.containsMouse && !mouse.pressed
        anchors.fill: parent
        color: Metro.hover
    }

    Item {
        id: frontFace
        anchors.fill: parent
        visible: root.flipAngle <= 90
        transform: Rotation {
            origin.x: root.width / 2
            origin.y: root.height / 2
            axis { x: 0; y: 1; z: 0 }
            angle: root.flipAngle
        }

        Text {
            id: glyphText
            visible: root.iconSource.length === 0 && root.centerText.length === 0
            x: 12
            y: 12
            text: root.glyph.length > 0 ? root.glyph : root.title.substring(0, 1)
            color: root.foreground
            font.family: root.glyphIsIcon ? "Segoe MDL2 Assets" : Metro.fontFamily
            font.pixelSize: root.tileSize === "small" ? 32 : 44
            font.weight: 300
        }

        Image {
            visible: root.iconSource.length > 0
            source: root.iconSource
            x: 12
            y: 12
            width: 40
            height: 40
            fillMode: Image.PreserveAspectFit
            smooth: true
        }

        Text {
            visible: root.centerText.length > 0
            anchors.centerIn: parent
            text: root.centerText
            color: root.foreground
            font.family: Metro.fontFamily
            font.pixelSize: root.tileSize === "large" ? Metro.type.display.size : Metro.type.subtitle.size
            font.weight: root.tileSize === "large" ? Metro.type.display.weight : Metro.type.subtitle.weight
        }

        Text {
            x: 12
            y: root.height - height - 12
            width: root.width - 24
            text: root.title
            elide: Text.ElideRight
            color: root.foreground
            font.family: Metro.fontFamily
            font.pixelSize: Metro.type.body.size
            font.weight: Metro.type.body.weight
        }

        Badge {
            visible: root.badge > 0
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 8
            text: root.badgeText
        }
    }

    Item {
        id: backFace
        anchors.fill: parent
        visible: root.flipAngle > 90
        transform: Rotation {
            origin.x: root.width / 2
            origin.y: root.height / 2
            axis { x: 0; y: 1; z: 0 }
            angle: root.flipAngle - 180
        }

        Text {
            x: 12
            y: 12
            width: root.width - 24
            text: root.backTitle
            elide: Text.ElideRight
            color: root.foreground
            font.family: Metro.fontFamily
            font.pixelSize: Metro.type.subtitle.size
            font.weight: Metro.type.subtitle.weight
        }
        Text {
            x: 12
            y: 16 + Metro.type.subtitle.lineHeight
            width: root.width - 24
            height: root.height - (16 + Metro.type.subtitle.lineHeight) - 12
            text: root.backText
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            color: root.foreground
            font.family: Metro.fontFamily
            font.pixelSize: Metro.type.body.size
            font.weight: Metro.type.body.weight
        }
    }

    // Flip affordance shown on hover for flipable tiles.
    Rectangle {
        z: 10
        visible: root.flipable && mouse.containsMouse
        width: 28
        height: 28
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 8
        radius: 0
        color: Metro.scrim

        Text {
            anchors.centerIn: parent
            text: "\uE946"
            color: Metro.paper
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: 14
        }

        MouseArea {
            anchors.fill: parent
            onClicked: root.flipped = !root.flipped
        }
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        onClicked: root.clicked()
    }

    scale: mouse.pressed ? 0.975 : 1.0
    Behavior on scale {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : Metro.motion.quick
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Metro.curveMain
        }
    }
}
