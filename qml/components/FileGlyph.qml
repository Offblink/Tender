import QtQuick
import QtQuick.Window
import Tender

// Hand-drawn file-manager glyphs (24x24 design box, M3 Expressive geometry).
// Theme-aware: uses the current accent and content tokens, redraws on change.
Item {
    id: root
    property string kind: "folder"
    property color accentColor: App.accentColor
    property color contentColor: Expressive.content
    property color variantColor: Expressive.contentVariant
    implicitWidth: 18
    implicitHeight: 18

    readonly property bool reduced: App.reducedMotion
    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1

    onKindChanged: canvas.requestPaint()
    onAccentColorChanged: canvas.requestPaint()
    onContentColorChanged: canvas.requestPaint()
    onVariantColorChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()

    function rgba(c, a) {
        var alpha = (a === undefined) ? c.a : (c.a * a)
        return "rgba(" + Math.round(c.r * 255) + "," + Math.round(c.g * 255) + ","
                + Math.round(c.b * 255) + "," + alpha + ")"
    }

    function roundRect(ctx, x, y, w, h, r) {
        r = Math.max(0, Math.min(r, w / 2, h / 2))
        ctx.beginPath()
        ctx.moveTo(x + r, y)
        ctx.arcTo(x + w, y, x + w, y + h, r)
        ctx.arcTo(x + w, y + h, x, y + h, r)
        ctx.arcTo(x, y + h, x, y, r)
        ctx.arcTo(x, y, x + w, y, r)
        ctx.closePath()
    }

    function drawFolder(ctx) {
        // Back sheet with tab (secondary tone).
        ctx.beginPath()
        ctx.moveTo(5.2, 4.4)
        ctx.lineTo(9.3, 4.4)
        ctx.quadraticCurveTo(10.3, 4.4, 10.9, 5.2)
        ctx.lineTo(11.7, 6.5)
        ctx.lineTo(18.6, 6.5)
        ctx.quadraticCurveTo(21.2, 6.5, 21.2, 9.1)
        ctx.lineTo(21.2, 17.6)
        ctx.quadraticCurveTo(21.2, 20.2, 18.6, 20.2)
        ctx.lineTo(5.4, 20.2)
        ctx.quadraticCurveTo(2.8, 20.2, 2.8, 17.6)
        ctx.lineTo(2.8, 6.8)
        ctx.quadraticCurveTo(2.8, 4.4, 5.2, 4.4)
        ctx.closePath()
        ctx.fillStyle = root.rgba(root.accentColor, 0.52)
        ctx.fill()

        // Front panel (accent solid), sitting lower so the tab reads clearly.
        roundRect(ctx, 2.8, 9.1, 18.4, 11.1, 2.3)
        ctx.fillStyle = root.rgba(root.accentColor, 1.0)
        ctx.fill()

        // Small tonal crease to give the panel an Expressive fold.
        ctx.beginPath()
        ctx.moveTo(6.0, 12.4)
        ctx.lineTo(14.6, 12.4)
        ctx.strokeStyle = root.rgba(root.contentColor, 0.18)
        ctx.lineWidth = 1.2
        ctx.lineCap = "round"
        ctx.stroke()
    }

    function drawRecycle(ctx) {
        var accent = root.accentColor
        // Handle arch.
        ctx.beginPath()
        ctx.moveTo(9.2, 6.0)
        ctx.lineTo(9.2, 5.2)
        ctx.quadraticCurveTo(9.2, 4.0, 10.4, 4.0)
        ctx.lineTo(13.6, 4.0)
        ctx.quadraticCurveTo(14.8, 4.0, 14.8, 5.2)
        ctx.lineTo(14.8, 6.0)
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.8
        ctx.lineCap = "round"
        ctx.stroke()

        // Lid bar.
        roundRect(ctx, 4.2, 6.0, 15.6, 2.2, 1.1)
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()

        // Bin body: trapezoid with rounded bottom corners.
        ctx.beginPath()
        ctx.moveTo(5.8, 9.4)
        ctx.lineTo(18.2, 9.4)
        ctx.lineTo(17.2, 18.5)
        ctx.quadraticCurveTo(17.0, 20.2, 15.3, 20.2)
        ctx.lineTo(8.7, 20.2)
        ctx.quadraticCurveTo(7.0, 20.2, 6.8, 18.5)
        ctx.closePath()
        ctx.fillStyle = root.rgba(accent, 0.20)
        ctx.fill()
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.7
        ctx.lineJoin = "round"
        ctx.stroke()

        // Two inner slits.
        ctx.beginPath()
        ctx.moveTo(10.1, 11.8)
        ctx.lineTo(10.1, 17.2)
        ctx.moveTo(13.9, 11.8)
        ctx.lineTo(13.9, 17.2)
        ctx.strokeStyle = root.rgba(accent, 0.85)
        ctx.lineWidth = 1.5
        ctx.lineCap = "round"
        ctx.stroke()
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        antialiasing: true
        onPaint: {
            var ctx = getContext("2d")
            ctx.save()
            ctx.setTransform(1, 0, 0, 1, 0, 0)
            ctx.clearRect(0, 0, width * 2, height * 2)
            ctx.restore()
            ctx.save()
            var s = Math.min(width, height) / 24
            ctx.translate(width / 2, height / 2)
            ctx.scale(s, s)
            ctx.translate(-12, -12)
            if (root.kind === "recycle")
                root.drawRecycle(ctx)
            else
                root.drawFolder(ctx)
            ctx.restore()
        }
    }
}
