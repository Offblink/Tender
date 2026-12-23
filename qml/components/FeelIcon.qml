import QtQuick
import QtQuick.Window
import Tender

// Hand-drawn media-viewer glyphs (24x24 design box, stroked M3/Expressive style).
// Theme-aware: uses the passed color token, redraws on change.
Item {
    id: root
    property string kind: ""
    property color color: Expressive.content
    property real lineWidth: 1.8
    implicitWidth: 20
    implicitHeight: 20

    onKindChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()
    Component.onCompleted: canvas.requestPaint()

    function drawHeart(ctx) {
        ctx.beginPath()
        ctx.moveTo(12, 20)
        ctx.bezierCurveTo(12, 20, 4, 15, 4, 9.5)
        ctx.bezierCurveTo(4, 6.8, 6.1, 5, 8.4, 5)
        ctx.bezierCurveTo(9.9, 5, 11.2, 5.8, 12, 7)
        ctx.bezierCurveTo(12.8, 5.8, 14.1, 5, 15.6, 5)
        ctx.bezierCurveTo(17.9, 5, 20, 6.8, 20, 9.5)
        ctx.bezierCurveTo(20, 15, 12, 20, 12, 20)
        ctx.closePath()
    }

    function drawRotateRight(ctx) {
        ctx.beginPath()
        ctx.arc(12, 12, 7, Math.PI * 0.15, Math.PI * 1.85, false)
        ctx.stroke()
        // Arrow head at the top-right end.
        ctx.beginPath()
        ctx.moveTo(18.2, 4.4)
        ctx.lineTo(18.1, 8.8)
        ctx.lineTo(14.4, 6.6)
        ctx.closePath()
        ctx.fill()
    }

    function draw(ctx) {
        var k = root.kind
        if (k === "openFile") {
            ctx.beginPath()
            ctx.moveTo(6, 3)
            ctx.lineTo(14, 3)
            ctx.lineTo(18, 7)
            ctx.lineTo(18, 21)
            ctx.lineTo(6, 21)
            ctx.closePath()
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(14, 3)
            ctx.lineTo(14, 7)
            ctx.lineTo(18, 7)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(9, 16)
            ctx.lineTo(15, 10)
            ctx.moveTo(10.6, 10)
            ctx.lineTo(15, 10)
            ctx.lineTo(15, 14.4)
            ctx.stroke()
        } else if (k === "openFolder") {
            ctx.beginPath()
            ctx.moveTo(3, 19.2)
            ctx.lineTo(3, 6.3)
            ctx.quadraticCurveTo(3, 5.3, 4, 5.3)
            ctx.lineTo(8.6, 5.3)
            ctx.lineTo(10.8, 7.6)
            ctx.lineTo(20, 7.6)
            ctx.quadraticCurveTo(21, 7.6, 21, 8.6)
            ctx.lineTo(21, 19.2)
            ctx.quadraticCurveTo(21, 20.2, 20, 20.2)
            ctx.lineTo(4, 20.2)
            ctx.quadraticCurveTo(3, 20.2, 3, 19.2)
            ctx.closePath()
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(3.2, 10.4)
            ctx.lineTo(20.8, 10.4)
            ctx.stroke()
        } else if (k === "folder") {
            ctx.beginPath()
            ctx.moveTo(3, 19.2)
            ctx.lineTo(3, 6.3)
            ctx.quadraticCurveTo(3, 5.3, 4, 5.3)
            ctx.lineTo(8.6, 5.3)
            ctx.lineTo(10.8, 7.6)
            ctx.lineTo(20, 7.6)
            ctx.quadraticCurveTo(21, 7.6, 21, 8.6)
            ctx.lineTo(21, 19.2)
            ctx.quadraticCurveTo(21, 20.2, 20, 20.2)
            ctx.lineTo(4, 20.2)
            ctx.quadraticCurveTo(3, 20.2, 3, 19.2)
            ctx.closePath()
            ctx.stroke()
        } else if (k === "refresh") {
            ctx.beginPath()
            ctx.arc(12, 12, 7.5, Math.PI * 0.15, Math.PI * 1.75, false)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(13.6, 3.4)
            ctx.lineTo(17.2, 6.6)
            ctx.lineTo(13.4, 8.0)
            ctx.stroke()
        } else if (k === "playlist") {
            var ys = [6.5, 12, 17.5]
            for (var i = 0; i < ys.length; ++i) {
                ctx.beginPath()
                ctx.arc(5, ys[i], 1.3, 0, Math.PI * 2)
                ctx.fill()
                ctx.beginPath()
                ctx.moveTo(9.5, ys[i])
                ctx.lineTo(20, ys[i])
                ctx.stroke()
            }
        } else if (k === "favorite") {
            drawHeart(ctx)
            ctx.stroke()
        } else if (k === "favoriteFilled") {
            drawHeart(ctx)
            ctx.fill()
        } else if (k === "delete") {
            ctx.beginPath()
            ctx.moveTo(4, 7)
            ctx.lineTo(20, 7)
            ctx.moveTo(9, 7)
            ctx.lineTo(9, 4.8)
            ctx.quadraticCurveTo(9, 4, 9.8, 4)
            ctx.lineTo(14.2, 4)
            ctx.quadraticCurveTo(15, 4, 15, 4.8)
            ctx.lineTo(15, 7)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(6, 7)
            ctx.lineTo(7, 19.4)
            ctx.quadraticCurveTo(7.1, 20.4, 8.1, 20.4)
            ctx.lineTo(15.9, 20.4)
            ctx.quadraticCurveTo(16.9, 20.4, 17, 19.4)
            ctx.lineTo(18, 7)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(10, 10.5)
            ctx.lineTo(10.4, 17)
            ctx.moveTo(14, 10.5)
            ctx.lineTo(13.6, 17)
            ctx.stroke()
        } else if (k === "fullscreen") {
            ctx.beginPath()
            ctx.moveTo(4, 9)
            ctx.lineTo(4, 5)
            ctx.quadraticCurveTo(4, 4, 5, 4)
            ctx.lineTo(9, 4)
            ctx.moveTo(15, 4)
            ctx.lineTo(19, 4)
            ctx.quadraticCurveTo(20, 4, 20, 5)
            ctx.lineTo(20, 9)
            ctx.moveTo(20, 15)
            ctx.lineTo(20, 19)
            ctx.quadraticCurveTo(20, 20, 19, 20)
            ctx.lineTo(15, 20)
            ctx.moveTo(9, 20)
            ctx.lineTo(5, 20)
            ctx.quadraticCurveTo(4, 20, 4, 19)
            ctx.lineTo(4, 15)
            ctx.stroke()
        } else if (k === "fullscreenExit") {
            ctx.beginPath()
            ctx.moveTo(4, 9)
            ctx.lineTo(9, 9)
            ctx.lineTo(9, 4)
            ctx.moveTo(20, 9)
            ctx.lineTo(15, 9)
            ctx.lineTo(15, 4)
            ctx.moveTo(20, 15)
            ctx.lineTo(15, 15)
            ctx.lineTo(15, 20)
            ctx.moveTo(4, 15)
            ctx.lineTo(9, 15)
            ctx.lineTo(9, 20)
            ctx.stroke()
        } else if (k === "sort") {
            ctx.beginPath()
            ctx.moveTo(4, 6)
            ctx.lineTo(20, 6)
            ctx.moveTo(4, 12)
            ctx.lineTo(15.5, 12)
            ctx.moveTo(4, 18)
            ctx.lineTo(11, 18)
            ctx.stroke()
        } else if (k === "rotateRight") {
            drawRotateRight(ctx)
        } else if (k === "rotateLeft") {
            ctx.save()
            ctx.translate(24, 0)
            ctx.scale(-1, 1)
            drawRotateRight(ctx)
            ctx.restore()
        } else if (k === "zoomIn" || k === "zoomOut") {
            ctx.beginPath()
            ctx.arc(10.5, 10.5, 5.6, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(14.8, 14.8)
            ctx.lineTo(20.4, 20.4)
            ctx.moveTo(7.8, 10.5)
            ctx.lineTo(13.2, 10.5)
            ctx.stroke()
            if (k === "zoomIn") {
                ctx.beginPath()
                ctx.moveTo(10.5, 7.8)
                ctx.lineTo(10.5, 13.2)
                ctx.stroke()
            }
        } else if (k === "zoomReset") {
            ctx.beginPath()
            ctx.moveTo(3.5, 8)
            ctx.lineTo(3.5, 3.5)
            ctx.lineTo(8, 3.5)
            ctx.moveTo(16, 3.5)
            ctx.lineTo(20.5, 3.5)
            ctx.lineTo(20.5, 8)
            ctx.moveTo(20.5, 16)
            ctx.lineTo(20.5, 20.5)
            ctx.lineTo(16, 20.5)
            ctx.moveTo(8, 20.5)
            ctx.lineTo(3.5, 20.5)
            ctx.lineTo(3.5, 16)
            ctx.stroke()
            ctx.strokeRect(8.5, 8.5, 7, 7)
        } else if (k === "close") {
            ctx.beginPath()
            ctx.moveTo(6, 6)
            ctx.lineTo(18, 18)
            ctx.moveTo(18, 6)
            ctx.lineTo(6, 18)
            ctx.stroke()
        } else if (k === "rename") {
            ctx.beginPath()
            ctx.moveTo(4, 20)
            ctx.lineTo(5.2, 15.6)
            ctx.lineTo(16.2, 4.6)
            ctx.lineTo(19.4, 7.8)
            ctx.lineTo(8.4, 18.8)
            ctx.closePath()
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(14.2, 6.6)
            ctx.lineTo(17.4, 9.8)
            ctx.stroke()
        } else if (k === "grid") {
            ctx.strokeRect(4, 4, 6.5, 6.5)
            ctx.strokeRect(13.5, 4, 6.5, 6.5)
            ctx.strokeRect(4, 13.5, 6.5, 6.5)
            ctx.strokeRect(13.5, 13.5, 6.5, 6.5)
        } else if (k === "prev") {
            ctx.beginPath()
            ctx.moveTo(15, 5)
            ctx.lineTo(8, 12)
            ctx.lineTo(15, 19)
            ctx.stroke()
        } else if (k === "next") {
            ctx.beginPath()
            ctx.moveTo(9, 5)
            ctx.lineTo(16, 12)
            ctx.lineTo(9, 19)
            ctx.stroke()
        } else if (k === "select") {
            ctx.strokeRect(4, 4, 16, 16)
            ctx.beginPath()
            ctx.moveTo(8, 12.2)
            ctx.lineTo(11, 15.2)
            ctx.lineTo(16.4, 9.2)
            ctx.stroke()
        } else if (k === "check") {
            ctx.beginPath()
            ctx.moveTo(5, 12.5)
            ctx.lineTo(10, 17.5)
            ctx.lineTo(19.5, 7)
            ctx.stroke()
        } else if (k === "play") {
            ctx.beginPath()
            ctx.moveTo(8, 5)
            ctx.lineTo(19, 12)
            ctx.lineTo(8, 19)
            ctx.closePath()
            ctx.fill()
        } else if (k === "pause") {
            ctx.fillRect(6.5, 5, 3.6, 14)
            ctx.fillRect(13.9, 5, 3.6, 14)
        } else if (k === "volume" || k === "muted") {
            ctx.beginPath()
            ctx.moveTo(4, 9.5)
            ctx.lineTo(8, 9.5)
            ctx.lineTo(12.5, 5.5)
            ctx.lineTo(12.5, 18.5)
            ctx.lineTo(8, 14.5)
            ctx.lineTo(4, 14.5)
            ctx.closePath()
            ctx.fill()
            if (k === "volume") {
                ctx.beginPath()
                ctx.arc(13, 12, 3.2, -Math.PI * 0.35, Math.PI * 0.35)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(13, 12, 6.2, -Math.PI * 0.35, Math.PI * 0.35)
                ctx.stroke()
            } else {
                ctx.beginPath()
                ctx.moveTo(15.5, 9)
                ctx.lineTo(20.5, 15)
                ctx.moveTo(20.5, 9)
                ctx.lineTo(15.5, 15)
                ctx.stroke()
            }
        } else if (k === "bookmark") {
            ctx.beginPath()
            ctx.moveTo(6, 4)
            ctx.lineTo(18, 4)
            ctx.lineTo(18, 20)
            ctx.lineTo(12, 15.5)
            ctx.lineTo(6, 20)
            ctx.closePath()
            ctx.stroke()
        } else if (k === "move") {
            ctx.beginPath()
            ctx.moveTo(3, 18.5)
            ctx.lineTo(3, 6.3)
            ctx.quadraticCurveTo(3, 5.3, 4, 5.3)
            ctx.lineTo(8.6, 5.3)
            ctx.lineTo(10.8, 7.6)
            ctx.lineTo(16, 7.6)
            ctx.quadraticCurveTo(17, 7.6, 17, 8.6)
            ctx.lineTo(17, 11)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(11.5, 15.5)
            ctx.lineTo(20.5, 15.5)
            ctx.moveTo(17.2, 12.2)
            ctx.lineTo(20.5, 15.5)
            ctx.lineTo(17.2, 18.8)
            ctx.stroke()
        }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            var ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            var w = width
            var h = height
            if (w <= 0 || h <= 0)
                return
            var s = Math.min(w, h) / 24.0
            ctx.save()
            ctx.translate((w - 24 * s) / 2, (h - 24 * s) / 2)
            ctx.scale(s, s)
            ctx.strokeStyle = root.color
            ctx.fillStyle = root.color
            ctx.lineWidth = root.lineWidth
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            root.draw(ctx)
            ctx.restore()
        }
    }
}
