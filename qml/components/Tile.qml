import QtQuick
import Tender

Item {
    id: root
    property string tileSize: "small"   // small | wide | large
    property color tileColor: Expressive.surfaceContainerHigh
    property color foreground: Expressive.content
    property string title: ""
    property string subtitle: ""
    property string glyph: ""
    property bool glyphIsIcon: false
    property string centerText: ""
    property string iconSource: ""
    property bool flipable: false
    property bool flipped: false
    property bool flipOnHover: false
    property bool hoverFlipActive: false
    property string backTitle: ""
    property string backText: ""
    property int badge: 0
    property bool selected: false
    property string badgeText: badge > 0 ? badge.toString() : ""
    readonly property bool hovered: hoverHandler.hovered && !mouse.dragActive

    signal clicked()
    signal rightClicked(real globalX, real globalY)

    property Item dragRoot: null
    property string dragCardId: ""

    width: tileSize === "small" ? Expressive.grid.tile : Expressive.grid.tileWide
    height: tileSize === "large" ? Expressive.grid.tileLarge : Expressive.grid.tile

    property real flipAngle: (flipped || hoverFlipActive) ? 180 : 0
    readonly property color contrastForeground: Expressive.contrastColor(root.tileColor)

    HoverHandler {
        id: hoverHandler
        onHoveredChanged: {
            if (!root.flipOnHover)
                return
            if (hovered) {
                if (App.reducedMotion)
                    return
                root.hoverFlipActive = true
                hoverFlipHold.restart()
            } else {
                hoverFlipHold.stop()
                root.hoverFlipActive = false
            }
        }
    }

    Timer {
        id: hoverFlipHold
        interval: 1200
        onTriggered: root.hoverFlipActive = false
    }

    Behavior on flipAngle {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : Expressive.motion.flip
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: root.tileSize === "small" ? Expressive.shapeLgInc : Expressive.shapeXl
        color: root.tileColor
        border.width: root.selected ? 2 : 0
        border.color: App.accentColor

        Behavior on color {
            ColorAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveDefaultEffects
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: root.tileSize === "small" ? Expressive.shapeLgInc : Expressive.shapeXl
        color: Expressive.withAlpha(root.contrastForeground, 0.10)
        border.width: 1.5
        border.color: Expressive.withAlpha(root.contrastForeground, 0.42)
        opacity: root.hovered && !mouse.pressed ? 1 : 0
        Behavior on opacity {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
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
            font.family: root.glyphIsIcon ? "Segoe MDL2 Assets" : Expressive.fontFamily
            font.pixelSize: root.tileSize === "small" ? 32 : 44
            font.weight: 400
        }

        Image {
            visible: root.iconSource.length > 0
            source: root.iconSource
            x: 12
            y: 12
            width: 40
            height: 40
            sourceSize.width: 64
            sourceSize.height: 64
            fillMode: Image.PreserveAspectFit
            smooth: true
        }

        Text {
            visible: root.centerText.length > 0
            anchors.centerIn: parent
            text: root.centerText
            color: root.foreground
            font.family: Expressive.fontFamily
            font.pixelSize: root.tileSize === "large" ? Expressive.type.display.size : Expressive.type.subtitle.size
            font.weight: root.tileSize === "large" ? Expressive.type.display.weight : Expressive.type.subtitle.weight
        }

        Text {
            x: 12
            y: root.height - height - 12
            width: root.width - 24
            text: root.title
            elide: Text.ElideRight
            color: root.foreground
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.body.size
            font.weight: Expressive.type.body.weight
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
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.subtitle.size
            font.weight: Expressive.type.subtitle.weight
        }
        Text {
            x: 12
            y: 16 + Expressive.type.subtitle.lineHeight
            width: root.width - 24
            height: root.height - (16 + Expressive.type.subtitle.lineHeight) - 12
            text: root.backText
            wrapMode: Text.Wrap
            elide: Text.ElideRight
            color: root.foreground
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.body.size
            font.weight: Expressive.type.body.weight
        }
    }

    // Flip affordance shown on hover for flipable tiles.
    Rectangle {
        id: flipBadge
        z: 10
        visible: root.flipable && opacity > 0.01
        opacity: root.hovered && !mouse.pressed ? 1 : 0
        scale: root.hovered ? 1.0 : 0.7
        width: 28
        height: 28
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 8
        radius: Expressive.shapeFull
        color: Expressive.withAlpha(root.contrastForeground, 0.16)
        border.width: 1
        border.color: Expressive.withAlpha(root.contrastForeground, 0.38)

        Behavior on opacity {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
        Behavior on scale {
            enabled: !App.reducedMotion
            NumberAnimation {
                duration: 180
                easing.type: Easing.OutBack
                easing.overshoot: 1.12
            }
        }

        Text {
            anchors.centerIn: parent
            text: "\uE946"
            color: root.contrastForeground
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
    acceptedButtons: Qt.LeftButton | Qt.RightButton
    preventStealing: root.dragRoot !== null && root.dragCardId.length > 0
    property bool dragActive: false
        property bool dragged: false

        onPressed: (event) => {
            dragActive = false
            dragged = false
            if (root.dragRoot && root.dragCardId.length > 0 && event.button === Qt.LeftButton) {
                var p = mouse.mapToItem(root.dragRoot, event.x, event.y)
                root.dragRoot.beginDrag(root.dragCardId, p)
                dragActive = true
            }
        }
        onPositionChanged: (event) => {
            if (!dragActive || !pressed || !root.dragRoot)
                return
            var p = mouse.mapToItem(root.dragRoot, event.x, event.y)
            root.dragRoot.updateDrag(root.dragCardId, p)
            if (root.dragRoot.didDrag)
                dragged = true
        }
        onReleased: (event) => {
            if (dragActive && root.dragRoot) {
                if (root.dragRoot.didDrag)
                    dragged = true
                root.dragRoot.endDrag(root.dragCardId)
                dragActive = false
            }
        }
        onCanceled: {
            if (dragActive && root.dragRoot)
                root.dragRoot.endDrag(root.dragCardId)
            dragActive = false
            dragged = false
        }
        onClicked: (event) => {
            if (dragged) {
                dragged = false
                return
            }
            if (event.button === Qt.RightButton) {
                var p = mouse.mapToGlobal(event.x, event.y)
                root.rightClicked(p.x, p.y)
            } else {
                root.clicked()
            }
        }
    }

    scale: mouse.dragActive ? 1.0 : (mouse.pressed ? 0.96 : (hovered ? 1.025 : 1.0))
    Behavior on scale {
        NumberAnimation {
            duration: App.reducedMotion ? 1 : (mouse.pressed ? 120 : 200)
            easing.type: Easing.OutBack
            easing.overshoot: mouse.pressed ? 1.04 : 1.08
        }
    }

    transform: Translate {
        y: hovered && !mouse.pressed ? -2 : 0
        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                easing.type: Easing.OutCubic
            }
        }
    }
}
