import QtQuick
import QtQuick.Window
import Tender

// Hand-drawn file-manager glyphs (24x24 design box, M3 Expressive geometry).
// Theme-aware: uses the current accent and content tokens, redraws on change.
// Zero Windows/Shell icons: every kind in FileIconTheme is drawn here.
Item {
    id: root
    property string kind: "folder"
    property color accentColor: TenderTheme.accentColor
    property color contentColor: Expressive.content
    property color variantColor: Expressive.contentVariant
    property color surfaceColor: Expressive.surface
    implicitWidth: 18
    implicitHeight: 18

    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1

    onKindChanged: canvas.requestPaint()
    onAccentColorChanged: canvas.requestPaint()
    onContentColorChanged: canvas.requestPaint()
    onVariantColorChanged: canvas.requestPaint()
    onSurfaceColorChanged: canvas.requestPaint()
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

    function pagePath(ctx, x, y, w, h) {
        var fold = 4.2
        ctx.beginPath()
        ctx.moveTo(x + 2, y)
        ctx.lineTo(x + w - fold, y)
        ctx.lineTo(x + w, y + fold)
        ctx.lineTo(x + w, y + h - 2)
        ctx.quadraticCurveTo(x + w, y + h, x + w - 2, y + h)
        ctx.lineTo(x + 2, y + h)
        ctx.quadraticCurveTo(x, y + h, x, y + h - 2)
        ctx.lineTo(x, y + 2)
        ctx.quadraticCurveTo(x, y, x + 2, y)
        ctx.closePath()
    }

    function drawPage(ctx, emblem) {
        var accent = root.accentColor
        pagePath(ctx, 5.6, 2.8, 12.8, 18.4)
        ctx.fillStyle = root.rgba(accent, 0.16)
        ctx.fill()
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.6
        ctx.lineJoin = "round"
        ctx.stroke()
        // Fold crease.
        ctx.beginPath()
        ctx.moveTo(14.2, 2.8)
        ctx.lineTo(14.2, 7.0)
        ctx.lineTo(18.4, 7.0)
        ctx.strokeStyle = root.rgba(accent, 0.85)
        ctx.lineWidth = 1.3
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        ctx.stroke()
        if (emblem)
            emblem(ctx)
    }

    function line(ctx, x1, y1, x2, y2, color, width) {
        ctx.beginPath()
        ctx.moveTo(x1, y1)
        ctx.lineTo(x2, y2)
        ctx.strokeStyle = color
        ctx.lineWidth = width
        ctx.lineCap = "round"
        ctx.stroke()
    }

    function drawFolder(ctx) {
        var accent = root.accentColor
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
        ctx.fillStyle = root.rgba(accent, 0.52)
        ctx.fill()

        // Front panel (accent solid), sitting lower so the tab reads clearly.
        roundRect(ctx, 2.8, 9.1, 18.4, 11.1, 2.3)
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()

        // Small tonal crease to give the panel an Expressive fold.
        line(ctx, 6.0, 12.4, 14.6, 12.4, root.rgba(root.contentColor, 0.18), 1.2)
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
        line(ctx, 10.1, 11.8, 10.1, 17.2, root.rgba(accent, 0.85), 1.5)
        line(ctx, 13.9, 11.8, 13.9, 17.2, root.rgba(accent, 0.85), 1.5)
    }

    function drawDrive(ctx) {
        var accent = root.accentColor
        // Rounded disk/box body (geometric, never a Windows logo).
        roundRect(ctx, 2.8, 6.6, 18.4, 10.8, 3.2)
        ctx.fillStyle = root.rgba(accent, 0.18)
        ctx.fill()
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.8
        ctx.stroke()
        // Front slot.
        line(ctx, 6.2, 11.2, 14.2, 11.2, root.rgba(accent, 0.95), 1.6)
        // Activity LED.
        ctx.beginPath()
        ctx.arc(17.4, 11.2, 1.35, 0, Math.PI * 2)
        ctx.fillStyle = root.rgba(root.contentColor, 0.85)
        ctx.fill()
        // Base line hint.
        line(ctx, 6.4, 20.0, 17.6, 20.0, root.rgba(accent, 0.45), 1.4)
    }

    function drawTender(ctx) {
        var accent = root.accentColor
        roundRect(ctx, 2.8, 2.8, 18.4, 18.4, 6.0)
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()
        // Geometric T mark punched in surface colour.
        roundRect(ctx, 7.4, 7.6, 9.2, 2.4, 1.2)
        ctx.fillStyle = root.rgba(root.surfaceColor, 1.0)
        ctx.fill()
        roundRect(ctx, 10.8, 7.6, 2.4, 8.8, 1.2)
        ctx.fillStyle = root.rgba(root.surfaceColor, 1.0)
        ctx.fill()
    }

    function drawFeel(ctx) {
        var accent = root.accentColor
        roundRect(ctx, 2.8, 2.8, 18.4, 18.4, 6.0)
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()
        // Play triangle punched in surface colour (media viewer identity).
        ctx.beginPath()
        ctx.moveTo(9.4, 7.2)
        ctx.lineTo(17.0, 12.0)
        ctx.lineTo(9.4, 16.8)
        ctx.closePath()
        ctx.fillStyle = root.rgba(root.surfaceColor, 1.0)
        ctx.fill()
    }

    function drawTransfer(ctx) {
        var accent = root.accentColor
        roundRect(ctx, 2.8, 2.8, 18.4, 18.4, 6.0)
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()
        var ink = root.rgba(root.surfaceColor, 1.0)
        // Upper arrow pointing right.
        line(ctx, 6.4, 9.4, 16.4, 9.4, ink, 2.0)
        ctx.beginPath()
        ctx.moveTo(18.2, 9.4)
        ctx.lineTo(14.6, 6.9)
        ctx.lineTo(14.6, 11.9)
        ctx.closePath()
        ctx.fillStyle = ink
        ctx.fill()
        // Lower arrow pointing left.
        line(ctx, 17.6, 14.6, 7.6, 14.6, ink, 2.0)
        ctx.beginPath()
        ctx.moveTo(5.8, 14.6)
        ctx.lineTo(9.4, 12.1)
        ctx.lineTo(9.4, 17.1)
        ctx.closePath()
        ctx.fillStyle = ink
        ctx.fill()
    }

    function drawImage(ctx) {
        var accent = root.accentColor
        roundRect(ctx, 3.2, 4.8, 17.6, 14.4, 2.8)
        ctx.fillStyle = root.rgba(accent, 0.14)
        ctx.fill()
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.7
        ctx.stroke()
        // Sun.
        ctx.beginPath()
        ctx.arc(8.2, 9.2, 1.7, 0, Math.PI * 2)
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()
        // Mountain.
        ctx.beginPath()
        ctx.moveTo(4.6, 17.6)
        ctx.lineTo(9.8, 12.4)
        ctx.lineTo(13.2, 15.8)
        ctx.lineTo(15.6, 13.4)
        ctx.lineTo(19.4, 17.6)
        ctx.closePath()
        ctx.fillStyle = root.rgba(accent, 0.92)
        ctx.fill()
    }

    function drawVideo(ctx) {
        var accent = root.accentColor
        roundRect(ctx, 2.8, 4.8, 18.4, 14.4, 3.2)
        ctx.fillStyle = root.rgba(accent, 0.16)
        ctx.fill()
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.7
        ctx.stroke()
        // Play triangle.
        ctx.beginPath()
        ctx.moveTo(9.6, 8.2)
        ctx.lineTo(16.2, 12.0)
        ctx.lineTo(9.6, 15.8)
        ctx.closePath()
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()
    }

    function drawAudio(ctx) {
        var accent = root.accentColor
        // Note head.
        ctx.beginPath()
        ctx.ellipse(6.4, 15.0, 3.2, 2.4, 0, 0, Math.PI * 2)
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()
        // Stem.
        line(ctx, 9.4, 15.4, 9.4, 6.2, root.rgba(accent, 1.0), 1.9)
        // Flag.
        ctx.beginPath()
        ctx.moveTo(9.4, 6.2)
        ctx.quadraticCurveTo(15.6, 6.8, 15.4, 11.6)
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.9
        ctx.lineCap = "round"
        ctx.stroke()
    }

    function drawArchive(ctx) {
        var accent = root.accentColor
        roundRect(ctx, 4.2, 3.6, 15.6, 16.8, 2.6)
        ctx.fillStyle = root.rgba(accent, 0.16)
        ctx.fill()
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.7
        ctx.stroke()
        line(ctx, 12.0, 4.2, 12.0, 20.0, root.rgba(accent, 0.95), 1.5)
        for (var i = 0; i < 4; ++i) {
            var y = 6.6 + i * 3.2
            line(ctx, 10.0, y, 14.0, y, root.rgba(accent, 0.7), 1.2)
        }
    }

    function drawCode(ctx) {
        var accent = root.accentColor
        drawPage(ctx, function(inner) {
            inner.beginPath()
            inner.moveTo(10.6, 11.4)
            inner.lineTo(7.8, 14.0)
            inner.lineTo(10.6, 16.6)
            inner.moveTo(13.4, 11.4)
            inner.lineTo(16.2, 14.0)
            inner.lineTo(13.4, 16.6)
            inner.strokeStyle = root.rgba(accent, 1.0)
            inner.lineWidth = 1.7
            inner.lineCap = "round"
            inner.lineJoin = "round"
            inner.stroke()
        })
    }

    function drawDoc(ctx) {
        var accent = root.accentColor
        drawPage(ctx, function(inner) {
            root.line(inner, 8.2, 11.2, 15.8, 11.2, root.rgba(accent, 0.95), 1.6)
            root.line(inner, 8.2, 14.4, 15.8, 14.4, root.rgba(accent, 0.7), 1.4)
            root.line(inner, 8.2, 17.4, 13.2, 17.4, root.rgba(accent, 0.7), 1.4)
        })
    }

    function drawText(ctx) {
        var accent = root.accentColor
        drawPage(ctx, function(inner) {
            root.line(inner, 8.2, 10.6, 15.8, 10.6, root.rgba(accent, 0.95), 1.5)
            root.line(inner, 8.2, 13.4, 15.8, 13.4, root.rgba(accent, 0.7), 1.4)
            root.line(inner, 8.2, 16.2, 15.8, 16.2, root.rgba(accent, 0.7), 1.4)
            root.line(inner, 8.2, 19.0, 12.4, 19.0, root.rgba(accent, 0.7), 1.4)
        })
    }

    function drawPdf(ctx) {
        var accent = root.accentColor
        drawPage(ctx, function(inner) {
            root.roundRect(inner, 7.4, 11.6, 9.2, 6.4, 1.8)
            inner.fillStyle = root.rgba(accent, 0.95)
            inner.fill()
            root.line(inner, 9.2, 14.0, 14.8, 14.0, root.rgba(root.surfaceColor, 0.9), 1.2)
            root.line(inner, 9.2, 16.0, 12.8, 16.0, root.rgba(root.surfaceColor, 0.9), 1.2)
        })
    }

    function drawExe(ctx) {
        var accent = root.accentColor
        // Window frame with title bar + bolt.
        roundRect(ctx, 3.0, 4.6, 18.0, 14.8, 2.8)
        ctx.fillStyle = root.rgba(accent, 0.15)
        ctx.fill()
        ctx.strokeStyle = root.rgba(accent, 1.0)
        ctx.lineWidth = 1.7
        ctx.stroke()
        line(ctx, 3.4, 8.6, 20.6, 8.6, root.rgba(accent, 0.9), 1.4)
        ctx.beginPath()
        ctx.arc(6.6, 6.6, 0.9, 0, Math.PI * 2)
        ctx.arc(9.4, 6.6, 0.9, 0, Math.PI * 2)
        ctx.fillStyle = root.rgba(accent, 0.95)
        ctx.fill()
        // Center play/bolt triangle.
        ctx.beginPath()
        ctx.moveTo(9.0, 10.6)
        ctx.lineTo(16.0, 14.0)
        ctx.lineTo(9.0, 17.4)
        ctx.closePath()
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()
    }

    function drawLnk(ctx) {
        var accent = root.accentColor
        drawPage(ctx, null)
        // Shortcut badge in the corner with an arrow.
        roundRect(ctx, 2.8, 12.6, 9.6, 9.6, 2.6)
        ctx.fillStyle = root.rgba(accent, 1.0)
        ctx.fill()
        line(ctx, 5.8, 19.0, 9.4, 15.4, root.rgba(root.surfaceColor, 1.0), 1.6)
        ctx.beginPath()
        ctx.moveTo(6.6, 15.2)
        ctx.lineTo(9.6, 15.2)
        ctx.lineTo(9.6, 18.2)
        ctx.strokeStyle = root.rgba(root.surfaceColor, 1.0)
        ctx.lineWidth = 1.6
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        ctx.stroke()
    }

    function drawFile(ctx) {
        var accent = root.accentColor
        drawPage(ctx, function(inner) {
            root.line(inner, 8.2, 12.0, 15.8, 12.0, root.rgba(accent, 0.75), 1.5)
            root.line(inner, 8.2, 15.2, 15.8, 15.2, root.rgba(accent, 0.55), 1.4)
            root.line(inner, 8.2, 18.2, 12.8, 18.2, root.rgba(accent, 0.55), 1.4)
        })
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
            switch (root.kind) {
            case "recycle": root.drawRecycle(ctx); break
            case "drive": root.drawDrive(ctx); break
            case "tender": root.drawTender(ctx); break
            case "feel": root.drawFeel(ctx); break
            case "transfer": root.drawTransfer(ctx); break
            case "image": root.drawImage(ctx); break
            case "video": root.drawVideo(ctx); break
            case "audio": root.drawAudio(ctx); break
            case "archive": root.drawArchive(ctx); break
            case "code": root.drawCode(ctx); break
            case "doc": root.drawDoc(ctx); break
            case "text": root.drawText(ctx); break
            case "pdf": root.drawPdf(ctx); break
            case "exe": root.drawExe(ctx); break
            case "lnk": root.drawLnk(ctx); break
            case "file": root.drawFile(ctx); break
            default: root.drawFolder(ctx); break
            }
            ctx.restore()
        }
    }
}
