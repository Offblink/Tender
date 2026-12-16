import QtQuick
import Wag

Item {
    id: root
    implicitWidth: 32
    implicitHeight: 32

    property color color: Expressive.content

    Canvas {
        id: canvas
        anchors.fill: parent

        Connections {
            target: Expressive
            function onDarkChanged() { canvas.requestPaint() }
        }
        Connections {
            target: root
            function onColorChanged() { canvas.requestPaint() }
        }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const c = root.color
            ctx.strokeStyle = c
            ctx.fillStyle = c
            ctx.lineCap = "round"
            ctx.lineJoin = "round"

            // Rounded square frame
            ctx.lineWidth = 2.2
            const x = 5, y = 4, w = 22, h = 24, r = 6
            ctx.beginPath()
            ctx.moveTo(x + r, y)
            ctx.lineTo(x + w - r, y)
            ctx.quadraticCurveTo(x + w, y, x + w, y + r)
            ctx.lineTo(x + w, y + h - r)
            ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h)
            ctx.lineTo(x + r, y + h)
            ctx.quadraticCurveTo(x, y + h, x, y + h - r)
            ctx.lineTo(x, y + r)
            ctx.quadraticCurveTo(x, y, x + r, y)
            ctx.closePath()
            ctx.stroke()

            // Bell outline (shifted left to leave room for zZ)
            const cx = 13.5
            ctx.lineWidth = 1.8
            ctx.beginPath()
            ctx.moveTo(cx - 4.4, 21.6)
            ctx.quadraticCurveTo(cx - 2.4, 20.6, cx - 2.4, 17.2)
            ctx.quadraticCurveTo(cx - 2.4, 14.2, cx, 13.6)
            ctx.quadraticCurveTo(cx + 2.4, 14.2, cx + 2.4, 17.2)
            ctx.quadraticCurveTo(cx + 2.4, 20.6, cx + 4.4, 21.6)
            ctx.closePath()
            ctx.stroke()

            // Clapper
            ctx.beginPath()
            ctx.arc(cx, 22.6, 1.3, 0, Math.PI)
            ctx.stroke()

            // zZ to the upper-right of the bell
            ctx.lineWidth = 1.5
            ctx.beginPath()
            ctx.moveTo(18.4, 15.2)
            ctx.lineTo(21.2, 15.2)
            ctx.lineTo(18.4, 18.2)
            ctx.lineTo(21.2, 18.2)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(18.4, 11.0)
            ctx.lineTo(22.2, 11.0)
            ctx.lineTo(18.4, 14.2)
            ctx.lineTo(22.2, 14.2)
            ctx.stroke()
        }
    }
}
