import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Tender

// Animated vector glyphs for the taskbar, flyout and search rows.
// Drawn with Canvas in a 24x24 design box (centered), scaled to the item.
Item {
    id: root

    property string kind: ""
    property bool hovered: false
    property bool selected: false
    property bool dragging: false
    property bool pressed: false
    property bool active: false

    // Data inputs (only the ones relevant to `kind` are read).
    property real level: 0
    property bool muted: false
    property bool available: true
    property bool wifiConnected: false
    property bool wifiEnabled: false
    property bool internetConnected: false
    property bool networkConnected: false
    property bool hotspot: false
    property bool bluetooth: false
    property bool busy: false
    property bool charging: false
    property int launchTick: 0
    property int queryTick: 0

    property color color: Expressive.content
    property color accentColor: TenderTheme.accentColor
    property color errorColor: Expressive.error

    readonly property bool reduced: TenderTheme.reducedMotion
    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1

    property real hoverAmt: hovered ? 1 : 0
    Behavior on hoverAmt {
        enabled: !root.reduced
        NumberAnimation {
            duration: root.hovered ? 160 : 120
            easing.type: Easing.OutCubic
        }
    }

    property real ripple: 0
    property real pulse: 0
    property real launch: 1
    property real timerPhase: 0
    // A glyph can share another glyph's phase (e.g. the taskbar's charging
    // bolt follows its battery glyph) so both sweeps advance on one timer and
    // one repaint per tick instead of two independent timers drifting apart.
    property bool externalPhase: false
    property real phaseInput: 0
    readonly property real phase: externalPhase ? phaseInput : timerPhase
    property real winSpinAmt: (kind === "win" && hovered && !active) ? 1 : 0
    property real winMergeAmt: (kind === "win" && active) ? 1 : 0
    property real muteAmt: (kind === "volume" && muted) ? 1 : 0

    Behavior on muteAmt {
        enabled: !root.reduced
        NumberAnimation {
            duration: root.muteAmt > 0.5 ? 220 : 240
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.65, 0.0, 0.35, 1.0]
        }
    }

    Behavior on winSpinAmt {
        enabled: !root.reduced
        NumberAnimation {
            duration: root.winSpinAmt > 0.5 ? 220 : 180
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.65, 0.0, 0.35, 1.0]
        }
    }
    Behavior on winMergeAmt {
        enabled: !root.reduced
        NumberAnimation {
            duration: root.winMergeAmt > 0.5 ? 380 : 280
            easing.type: Easing.BezierSpline
            easing.bezierCurve: [0.65, 0.0, 0.35, 1.0]
        }
    }

    readonly property int rippleDuration: {
        if (kind === "websearch")
            return 720
        if (kind === "battery")
            return 400
        if (kind === "wifi")
            return 280
        if (kind === "brightness")
            return 220
        if (kind === "volume")
            return 240
        return 200
    }

    readonly property bool windowShown: Window.window ? Window.window.visible : true

    readonly property bool phaseNeeded: {
        if (reduced || !visible || dragging || !windowShown || externalPhase)
            return false
        // Battery's charging sweep is rendered as a plain QML overlay (see
        // batteryChargeOverlay) driven by the same throttled phase; the Canvas
        // itself only repaints for the lightning bolt glyph and transient
        // hover/launch effects.
        if (kind === "charging")
            return true
        if (kind === "battery")
            return charging
        if (kind === "wifi")
            return busy
        if (kind === "win")
            return hovered || (launch > 0 && launch < 1)
        if (kind === "face" || kind === "fingerprint")
            return active
        return false
    }

    readonly property real targetFill: (available && level >= 0)
        ? Math.max(0, Math.min(1, level / 100))
        : 0
    property real batteryFill: 0
    Behavior on batteryFill {
        enabled: !root.reduced
        NumberAnimation { duration: 250; easing.type: Easing.OutCubic }
    }
    onTargetFillChanged: batteryFill = targetFill

    scale: pressed ? 0.92 : 1
    Behavior on scale {
        enabled: !root.reduced
        NumberAnimation {
            duration: root.pressed ? 90 : 240
            easing.type: root.pressed ? Easing.OutCubic : Easing.OutBack
            easing.overshoot: 1.04
        }
    }

    NumberAnimation {
        id: rippleAnim
        target: root
        property: "ripple"
        from: 0
        to: 1
        duration: root.reduced ? 1 : root.rippleDuration
        easing.type: Easing.OutCubic
    }
    NumberAnimation {
        id: pulseAnim
        target: root
        property: "pulse"
        from: 0
        to: 1
        duration: root.reduced ? 1 : 240
        easing.type: Easing.OutCubic
    }
    NumberAnimation {
        id: launchAnim
        target: root
        property: "launch"
        from: 0
        to: 1
        duration: root.reduced ? 1 : 260
        easing.type: Easing.OutCubic
    }
    readonly property int phaseDuration: (kind === "face" || kind === "fingerprint") ? 1500
                                          : (kind === "wifi" ? 1200
                                             : (kind === "win" ? 680 : 1600))
    property double phaseStartedAt: 0
    // Canvas repaints are expensive (JS 2D + texture upload on the main
    // thread), so phase-driven glyphs advance at ~30 fps instead of display
    // refresh rate. The visual loop is identical, at a third of the CPU cost.
    // The battery/charging sweeps are GPU overlays whose 1.6s loop still reads
    // smoothly at 15 fps; every phase tick repaints the whole taskbar window,
    // so those two glyphs use a slower 66ms cadence.
    readonly property int phaseInterval: (kind === "battery" || kind === "charging") ? 66 : 33
    Timer {
        id: phaseTimer
        interval: root.phaseInterval
        repeat: true
        running: root.phaseNeeded
        onRunningChanged: {
            if (running) {
                root.timerPhase = 0
                root.phaseStartedAt = Date.now()
            }
        }
        onTriggered: {
            var elapsed = Date.now() - root.phaseStartedAt
            root.timerPhase = (elapsed % root.phaseDuration) / root.phaseDuration
        }
    }

    // Sweep band polygon for the charging bolt: the bolt path clipped to the
    // horizontal strip [bandY, bandY + 3.2] (band x range -8..8 covers the
    // whole bolt), emitted as an SVG path in item pixel coordinates.
    readonly property string chargeSweepPath: {
        if (root.kind !== "charging" || root.reduced)
            return ""
        var bandY = -12 + 24 * root.phase
        var poly = [[1.5, -9.5], [-5.2, -0.5], [-0.6, -0.5], [-2.2, 9.5], [5.5, -1.2], [0.7, -1.2]]
        poly = clipY(poly, bandY, true)
        if (poly.length < 3)
            return ""
        poly = clipY(poly, bandY + 3.2, false)
        if (poly.length < 3)
            return ""
        var s = Math.min(root.width, root.height) / 24
        var cx = root.width / 2
        var cy = root.height / 2
        var out = ""
        for (var i = 0; i < poly.length; ++i) {
            var x = cx + poly[i][0] * s
            var y = cy + poly[i][1] * s
            out += (i === 0 ? "M " : " L ") + x.toFixed(3) + " " + y.toFixed(3)
        }
        return out + " Z"
    }

    function clipY(pts, limit, keepGreater) {
        // keepGreater: keep points with y >= limit; otherwise keep y <= limit.
        var out = []
        var n = pts.length
        for (var i = 0; i < n; ++i) {
            var a = pts[i]
            var b = pts[(i + 1) % n]
            var aIn = keepGreater ? (a[1] >= limit) : (a[1] <= limit)
            var bIn = keepGreater ? (b[1] >= limit) : (b[1] <= limit)
            if (aIn)
                out.push(a)
            if (aIn !== bIn) {
                var t = (limit - a[1]) / (b[1] - a[1])
                out.push([a[0] + (b[0] - a[0]) * t, limit])
            }
        }
        return out
    }

    function triggerPulse() {
        if (root.reduced) {
            root.pulse = 1
            canvas.requestPaint()
            return
        }
        pulseAnim.restart()
    }

    function triggerLaunch() {
        if (root.reduced) {
            root.launch = 1
            canvas.requestPaint()
            return
        }
        launchAnim.restart()
    }

    Component.onCompleted: {
        batteryFill = targetFill
        canvas.requestPaint()
    }

    onHoveredChanged: {
        if (hovered) {
            if (reduced) {
                ripple = 1
                canvas.requestPaint()
            } else {
                rippleAnim.restart()
            }
        } else {
            rippleAnim.stop()
            ripple = 0
            canvas.requestPaint()
        }
    }
    onDraggingChanged: {
        if (dragging) {
            rippleAnim.stop()
            ripple = 0
            pulseAnim.stop()
            pulse = 1
            canvas.requestPaint()
        }
    }
    onLevelChanged: {
        if (kind === "volume" || kind === "brightness" || kind === "battery")
            triggerPulse()
    }
    onMutedChanged: { if (kind === "volume") triggerPulse() }
    onAvailableChanged: canvas.requestPaint()
    onChargingChanged: {
        if (kind === "battery" || kind === "charging")
            triggerPulse()
        canvas.requestPaint()
    }
    onWifiConnectedChanged: { if (kind === "wifi") triggerPulse() }
    onWifiEnabledChanged: { if (kind === "wifi") triggerPulse() }
    onInternetConnectedChanged: { if (kind === "wifi") triggerPulse() }
    onNetworkConnectedChanged: { if (kind === "wifi") triggerPulse() }
    onHotspotChanged: { if (kind === "wifi") triggerPulse() }
    onBluetoothChanged: { if (kind === "wifi") triggerPulse() }
    onBusyChanged: canvas.requestPaint()
    onLaunchTickChanged: { if (launchTick > 0) triggerLaunch() }
    onQueryTickChanged: { if (queryTick > 0) triggerPulse() }
    onActiveChanged: canvas.requestPaint()
    onWinSpinAmtChanged: canvas.requestPaint()
    onWinMergeAmtChanged: canvas.requestPaint()
    onMuteAmtChanged: canvas.requestPaint()
    onHoverAmtChanged: {
        // Charging scales its content item on hover; the Canvas stays static.
        if (root.kind !== "charging")
            canvas.requestPaint()
    }
    onRippleChanged: canvas.requestPaint()
    onPulseChanged: canvas.requestPaint()
    onLaunchChanged: canvas.requestPaint()
    onPhaseChanged: {
        // Battery and charging sweeps are QML overlays, not Canvas drawing.
        if (root.kind !== "battery" && root.kind !== "charging")
            canvas.requestPaint()
    }
    onBatteryFillChanged: canvas.requestPaint()
    onColorChanged: canvas.requestPaint()
    onAccentColorChanged: canvas.requestPaint()
    onErrorColorChanged: canvas.requestPaint()
    onWidthChanged: canvas.requestPaint()
    onHeightChanged: canvas.requestPaint()
    onKindChanged: canvas.requestPaint()

    // Charging lightning breathing/hover boost is a GPU transform on this
    // container; every other glyph keeps scale 1.
    Item {
        id: glyphContent
        anchors.fill: parent
        transformOrigin: Item.Center
        scale: {
            if (root.kind !== "charging")
                return 1
            var hoverBoost = 1 + 0.10 * Math.max(0, Math.min(1, root.hoverAmt))
            if (root.reduced)
                return hoverBoost
            var breathe = 1 + 0.08 * (0.5 - 0.5 * Math.cos(root.phase * Math.PI * 2))
            return breathe * hoverBoost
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
                root.paint(ctx)
                ctx.restore()
            }
        }

        // Charging lightning sweep: the static Canvas only draws the bolt; the
        // travelling band is a GPU Shape whose polygon is the bolt clipped to
        // the band strip, so there is no per-frame Canvas repaint.
        Shape {
            id: chargingSweep
            anchors.fill: parent
            visible: root.kind === "charging" && !root.reduced
                     && root.chargeSweepPath.length > 0

            ShapePath {
                strokeWidth: 0
                strokeColor: "transparent"
                fillColor: Qt.rgba(root.color.r, root.color.g, root.color.b,
                                   root.color.a * 0.55)
                fillRule: ShapePath.WindingFill
                PathSvg {
                    path: root.chargeSweepPath
                }
            }
        }
    }

    // Charging sweep inside the battery fill: plain QML item driven by the
    // throttled phase timer (no per-frame Canvas repaint), pixel-equivalent to
    // the old drawBattery band in design coordinates (24x24 box centered in
    // the item).
    Item {
        id: batteryChargeOverlay
        anchors.fill: parent
        visible: root.kind === "battery" && root.charging && !root.reduced
                 && root.available && root.level >= 0
        scale: 1 + 0.05 * Math.sin(Math.max(0, Math.min(1, root.pulse)) * Math.PI)
        transformOrigin: Item.Center

        Rectangle {
            readonly property real s: Math.min(root.width, root.height) / 24
            readonly property real fw: Math.max(0, 16 * root.batteryFill)
            readonly property real bandW: Math.min(3, fw)
            visible: fw > bandW + 1
            width: bandW * s
            height: 4.8 * s
            radius: 1.2 * s
            color: Qt.rgba(root.color.r, root.color.g, root.color.b, root.color.a * 0.45)
            x: root.width / 2 + (-8.5 + (fw - bandW) * root.phase) * s
            y: root.height / 2 - 2.4 * s
        }
    }

    // ---------- paint helpers ----------
    function clamp(v, lo, hi) {
        return v < lo ? lo : (v > hi ? hi : v)
    }
    function easeOut(t) {
        var c = 1 - clamp(t, 0, 1)
        return 1 - c * c * c
    }
    function pulseWave() {
        return Math.sin(clamp(root.pulse, 0, 1) * Math.PI)
    }
    function paintColor(c, a) {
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
    function tilePath(ctx, cx, cy, sz, rTL, rTR, rBR, rBL) {
        var half = sz / 2
        var x0 = cx - half, y0 = cy - half, x1 = cx + half, y1 = cy + half
        ctx.beginPath()
        ctx.moveTo(x0 + rTL, y0)
        ctx.lineTo(x1 - rTR, y0)
        if (rTR > 0.01)
            ctx.quadraticCurveTo(x1, y0, x1, y0 + rTR)
        ctx.lineTo(x1, y1 - rBR)
        if (rBR > 0.01)
            ctx.quadraticCurveTo(x1, y1, x1 - rBR, y1)
        ctx.lineTo(x0 + rBL, y1)
        if (rBL > 0.01)
            ctx.quadraticCurveTo(x0, y1, x0, y1 - rBL)
        ctx.lineTo(x0, y0 + rTL)
        if (rTL > 0.01)
            ctx.quadraticCurveTo(x0, y0, x0 + rTL, y0)
        ctx.closePath()
    }

    function boltPath(ctx) {
        ctx.beginPath()
        ctx.moveTo(1.5, -9.5)
        ctx.lineTo(-5.2, -0.5)
        ctx.lineTo(-0.6, -0.5)
        ctx.lineTo(-2.2, 9.5)
        ctx.lineTo(5.5, -1.2)
        ctx.lineTo(0.7, -1.2)
        ctx.closePath()
    }

    function paint(ctx) {
        ctx.save()
        ctx.translate(width / 2, height / 2)
        var s = Math.min(width, height) / 24
        ctx.scale(s, s)
        var k = kind
        if (k === "win")
            drawWin(ctx)
        else if (k === "volume")
            drawVolume(ctx)
        else if (k === "brightness")
            drawBrightness(ctx)
        else if (k === "wifi")
            drawWifi(ctx)
        else if (k === "battery")
            drawBattery(ctx)
        else if (k === "charging")
            drawCharging(ctx)
        else if (k === "websearch")
            drawWebsearch(ctx)
        else if (k === "face")
            drawFace(ctx)
        else if (k === "fingerprint")
            drawFingerprint(ctx)
        else if (k === "check")
            drawCheck(ctx)
        else if (k === "help")
            drawHelp(ctx)
        ctx.restore()
    }

    // Circled check mark shown briefly when face recognition succeeds.
    function drawCheck(ctx) {
        var h = clamp(root.hoverAmt, 0, 1)
        ctx.save()
        ctx.scale(1 + 0.04 * h, 1 + 0.04 * h)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        ctx.strokeStyle = paintColor(root.color, 0.98)
        ctx.lineWidth = 1.6
        ctx.beginPath()
        ctx.arc(0, 0, 9.0, 0, Math.PI * 2)
        ctx.stroke()
        ctx.lineWidth = 2.0
        ctx.beginPath()
        ctx.moveTo(-4.2, 0.2)
        ctx.lineTo(-1.2, 3.2)
        ctx.lineTo(4.6, -3.0)
        ctx.stroke()
        ctx.restore()
    }

    // Line-art smiley in a circle (face unlock indicator). While active a
    // highlight arc sweeps around the face.
    function drawFace(ctx) {
        var h = clamp(root.hoverAmt, 0, 1)
        var active = root.active
        ctx.save()
        ctx.scale(1 + 0.04 * h, 1 + 0.04 * h)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        if (active && !root.reduced) {
            var a0 = root.phase * Math.PI * 2 - Math.PI / 2
            ctx.strokeStyle = paintColor(root.accentColor, 0.95)
            ctx.lineWidth = 1.7
            ctx.beginPath()
            ctx.arc(0, 0, 11.2, a0, a0 + Math.PI * 0.5, false)
            ctx.stroke()
        }
        ctx.strokeStyle = paintColor(root.color, 0.95)
        ctx.fillStyle = paintColor(root.color, 0.95)
        ctx.lineWidth = 1.55
        ctx.beginPath()
        ctx.arc(0, 0, 9.0, 0, Math.PI * 2)
        ctx.stroke()
        // Eyes: a gentle blink now and then while active.
        var blink = 0
        if (active && !root.reduced) {
            var bp = (root.phase * 1.0) % 1.0
            if (bp > 0.46 && bp < 0.52)
                blink = 1
        }
        if (blink > 0.5) {
            ctx.beginPath(); ctx.moveTo(-4.4, -1.8); ctx.lineTo(-2.2, -1.8); ctx.stroke()
            ctx.beginPath(); ctx.moveTo(2.2, -1.8); ctx.lineTo(4.4, -1.8); ctx.stroke()
        } else {
            ctx.beginPath(); ctx.arc(-3.3, -1.8, 1.05, 0, Math.PI * 2); ctx.fill()
            ctx.beginPath(); ctx.arc(3.3, -1.8, 1.05, 0, Math.PI * 2); ctx.fill()
        }
        ctx.beginPath()
        ctx.arc(0, 0.4, 4.7, Math.PI * 0.18, Math.PI * 0.82, false)
        ctx.stroke()
        ctx.restore()
    }

    // Circled line-art fingerprint (Windows Hello fingerprint indicator).
    // While active a highlight arc sweeps around the circle.
    function drawFingerprint(ctx) {
        var h = clamp(root.hoverAmt, 0, 1)
        var active = root.active
        ctx.save()
        ctx.scale(1 + 0.04 * h, 1 + 0.04 * h)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        if (active && !root.reduced) {
            var a0 = root.phase * Math.PI * 2 - Math.PI / 2
            ctx.strokeStyle = paintColor(root.accentColor, 0.95)
            ctx.lineWidth = 1.7
            ctx.beginPath()
            ctx.arc(0, 0, 11.2, a0, a0 + Math.PI * 0.5, false)
            ctx.stroke()
        }
        ctx.strokeStyle = paintColor(root.color, 0.95)
        ctx.lineWidth = 1.5
        ctx.beginPath()
        ctx.arc(0, 0, 9.0, 0, Math.PI * 2)
        ctx.stroke()
        ctx.lineWidth = 1.35
        for (var i = 0; i < 4; ++i) {
            var rad = 6.3 - i * 1.5
            ctx.beginPath()
            ctx.arc(0, 2.0, rad, Math.PI * 1.08, Math.PI * 1.92, false)
            ctx.stroke()
        }
        ctx.beginPath()
        ctx.moveTo(0, -1.2)
        ctx.lineTo(0, 2.6)
        ctx.stroke()
        ctx.restore()
    }

    // Circled question mark used by the help card.
    function drawHelp(ctx) {
        var h = clamp(root.hoverAmt, 0, 1)
        ctx.save()
        ctx.scale(1 + 0.04 * h, 1 + 0.04 * h)
        ctx.lineCap = "round"
        ctx.lineJoin = "round"
        ctx.strokeStyle = paintColor(root.color, 0.95)
        ctx.fillStyle = paintColor(root.color, 0.95)
        ctx.lineWidth = 1.55
        ctx.beginPath()
        ctx.arc(0, 0, 9.0, 0, Math.PI * 2)
        ctx.stroke()
        ctx.beginPath()
        ctx.arc(0, -3.1, 3.25, Math.PI * 1.06, Math.PI * 2.08, false)
        ctx.stroke()
        ctx.beginPath()
        ctx.moveTo(2.05, -0.8)
        ctx.quadraticCurveTo(0.7, 0.5, 0.0, 2.3)
        ctx.stroke()
        ctx.beginPath()
        ctx.arc(0, 5.9, 1.05, 0, Math.PI * 2)
        ctx.fill()
        ctx.restore()
    }

    function drawWin(ctx) {
        // "T" with a bamboo-copter rotor as its crossbar: at rest it reads as
        // a clean letter T; on hover/launch the two blades spin around the
        // hub with alternating tip bobbing, then settle flat when Start opens.
        var spin = clamp(root.winSpinAmt, 0, 1)
        var active = clamp(root.winMergeAmt, 0, 1)
        var h = clamp(root.hoverAmt, 0, 1)
        var fly = (root.launch > 0 && root.launch < 1)
            ? Math.sin(Math.PI * clamp(root.launch, 0, 1)) : 0
        var amp = Math.max(spin, fly)
        var ang = root.phase * Math.PI * 2
        var lift = -0.8 * active - 0.7 * h - 2.4 * fly
        var scaleUp = 1 + 0.05 * active + 0.04 * h + 0.05 * fly

        ctx.save()
        ctx.translate(0, lift)
        ctx.scale(scaleUp, scaleUp)

        // Expanding halo on hover / lift ring on launch.
        if (!root.reduced && root.ripple > 0 && root.ripple < 1) {
            var rr = 5.0 + 4.6 * root.ripple
            ctx.save()
            ctx.translate(0, -5.9)
            ctx.scale(1, 0.42)
            ctx.strokeStyle = paintColor(root.accentColor, 0.42 * (1 - root.ripple))
            ctx.lineWidth = 1.3
            ctx.beginPath()
            ctx.arc(0, 0, rr, 0, Math.PI * 2)
            ctx.stroke()
            ctx.restore()
        }
        if (fly > 0.01) {
            ctx.save()
            ctx.translate(0, 5.4)
            ctx.scale(1, 0.38)
            ctx.fillStyle = paintColor(root.accentColor, 0.22 * (1 - fly))
            ctx.beginPath()
            ctx.arc(0, 0, 5.0 + 3.4 * fly, 0, Math.PI * 2)
            ctx.fill()
            ctx.restore()
        }

        // Stem: letter T's vertical stroke, slightly tapered to the bottom.
        ctx.fillStyle = paintColor(root.color, 1)
        ctx.beginPath()
        ctx.moveTo(-1.95, -5.6)
        ctx.lineTo(1.95, -5.6)
        ctx.lineTo(1.45, 8.2)
        ctx.quadraticCurveTo(1.38, 9.7, 0, 9.7)
        ctx.quadraticCurveTo(-1.38, 9.7, -1.45, 8.2)
        ctx.closePath()
        ctx.fill()

        // Rotor blades: two tapered blades meeting at the hub. At rest they
        // lie flat as the T crossbar; spinning bobs the tips in opposition.
        var tipDy = Math.sin(ang) * 1.5 * amp
        var thick = 3.1 - 0.45 * amp
        for (var side = -1; side <= 1; side += 2) {
            var tx = side * 8.35
            var ty = -5.9 + side * tipDy
            ctx.save()
            ctx.beginPath()
            ctx.moveTo(0, -5.9 - thick * 0.42)
            ctx.quadraticCurveTo(tx * 0.55, -5.9 - thick * 0.74 + side * tipDy * 0.4,
                                 tx, ty - 1.35)
            ctx.quadraticCurveTo(tx + side * 0.95, ty, tx, ty + 1.35)
            ctx.quadraticCurveTo(tx * 0.55, -5.9 + thick * 0.74 + side * tipDy * 0.4,
                                 0, -5.9 + thick * 0.42)
            ctx.closePath()
            ctx.fillStyle = paintColor(root.color, 1)
            ctx.fill()
            ctx.restore()
        }

        // Hub: accent glow when active/launching, plain dot at rest.
        var glow = Math.max(active, fly, h * 0.55)
        ctx.fillStyle = glow > 0.02
            ? paintColor(root.accentColor, 0.55 + 0.45 * glow)
            : paintColor(root.color, 1)
        ctx.beginPath()
        ctx.arc(0, -5.9, 1.75 + 0.25 * glow, 0, Math.PI * 2)
        ctx.fill()
        if (glow > 0.02) {
            ctx.fillStyle = paintColor(root.color, 0.95)
            ctx.beginPath()
            ctx.arc(0, -5.9, 0.62, 0, Math.PI * 2)
            ctx.fill()
        }
        ctx.restore()
    }

    function speakerBody(ctx) {
        ctx.beginPath()
        ctx.moveTo(-11, -3.5)
        ctx.lineTo(-7.5, -3.5)
        ctx.lineTo(-2.5, -8)
        ctx.lineTo(-2.5, 8)
        ctx.lineTo(-7.5, 3.5)
        ctx.lineTo(-11, 3.5)
        ctx.closePath()
    }

    function drawVolume(ctx) {
        var a = root.available ? 1 : 0.38
        var h = clamp(root.hoverAmt, 0, 1)
        var pw = pulseWave()
        var mute = clamp(root.muteAmt, 0, 1)
        var sx0 = -11.2
        var sy0 = -8.6
        var sx1 = -0.5
        var sy1 = 8.6
        ctx.save()
        var sc = 1 + 0.06 * h + 0.06 * pw
        ctx.scale(sc, sc)
        ctx.fillStyle = paintColor(root.color, 1)
        ctx.strokeStyle = paintColor(root.color, 1)
        ctx.lineWidth = 1.7
        ctx.lineCap = "round"
        if (mute > 0.01) {
            var mdx = sx1 - sx0
            var mdy = sy1 - sy0
            var ml = Math.sqrt(mdx * mdx + mdy * mdy)
            var ux = mdx / ml
            var uy = mdy / ml
            var nx = -uy
            var ny = ux
            var gapHalf = 2.0 * clamp(mute * 1.4, 0, 1)
            for (var side = -1; side <= 1; side += 2) {
                ctx.save()
                var off = side * gapHalf
                var ax = sx0 + nx * off - ux * 40
                var ay = sy0 + ny * off - uy * 40
                var bx = sx1 + nx * off + ux * 40
                var by = sy1 + ny * off + uy * 40
                ctx.beginPath()
                ctx.moveTo(ax, ay)
                ctx.lineTo(bx, by)
                ctx.lineTo(bx + nx * side * 60, by + ny * side * 60)
                ctx.lineTo(ax + nx * side * 60, ay + ny * side * 60)
                ctx.closePath()
                ctx.clip()
                ctx.globalAlpha = a
                speakerBody(ctx)
                ctx.fill()
                ctx.restore()
            }
        } else {
            ctx.globalAlpha = a
            speakerBody(ctx)
            ctx.fill()
        }
        var inv = 1 - mute
        var arcs = root.level <= 0 ? 0 : (root.level <= 33 ? 1 : (root.level <= 66 ? 2 : 3))
        var spec = [[1.5, 4, 5.5], [4, 6.5, 9], [6.5, 9, 12.5]]
        for (var i = 0; i < arcs; ++i) {
            if (inv <= 0.001)
                break
            var ti = clamp((inv - i * 0.08) / 0.76, 0, 1)
            if (ti <= 0.001)
                continue
            var x = spec[i][0]
            var y = spec[i][1]
            var r = spec[i][2]
            var dx = x - Math.sqrt(Math.max(0.01, r * r - y * y))
            var startA = Math.atan2(-y, x - dx)
            var endA = Math.atan2(y, x - dx)
            var wave = 0
            if (root.hovered && root.ripple > 0 && root.ripple < 1) {
                var t = clamp((root.ripple - i * 0.12) / 0.76, 0, 1)
                wave = Math.sin(Math.PI * t)
            }
            ctx.save()
            var arcScale = 0.35 + 0.65 * easeOut(ti)
            ctx.scale(arcScale, arcScale)
            ctx.globalAlpha = a * easeOut(ti) * (1 - 0.65 * wave)
            ctx.beginPath()
            ctx.arc(dx, 0, r, startA, endA, false)
            ctx.stroke()
            ctx.restore()
        }
        if (mute > 0.001) {
            var prog = easeOut(clamp(mute * 1.05, 0, 1))
            ctx.save()
            ctx.globalAlpha = a * clamp(mute * 1.5, 0, 1)
            ctx.lineWidth = 1.9
            ctx.beginPath()
            ctx.moveTo(sx0, sy0)
            ctx.lineTo(sx0 + (sx1 - sx0) * prog, sy0 + (sy1 - sy0) * prog)
            ctx.stroke()
            ctx.restore()
        }
        ctx.restore()
    }

    function drawBrightness(ctx) {
        var a = root.available ? 1 : 0.38
        var b = root.available ? clamp(root.level / 100, 0, 1) : 0
        var h = clamp(root.hoverAmt, 0, 1)
        var pw = pulseWave()
        ctx.save()
        ctx.scale(1 + 0.05 * h, 1 + 0.05 * h)
        ctx.fillStyle = paintColor(root.color, 1)
        ctx.globalAlpha = a * clamp((root.available ? (0.55 + 0.45 * b) : 0.38) + 0.25 * h, 0, 1)
        ctx.beginPath()
        ctx.arc(0, 0, 3.5 * (1 + 0.08 * h), 0, Math.PI * 2)
        ctx.fill()

        ctx.strokeStyle = paintColor(root.color, 1)
        ctx.lineWidth = 1.7
        ctx.lineCap = "round"
        var r1 = 6.5
        var len = 2.6 * (0.65 + 0.5 * b) * (1 + 0.12 * pw) * (1 + 0.08 * h)
        var rot = h * (Math.PI / 8)
        for (var i = 0; i < 8; ++i) {
            var ang = i * Math.PI / 4 + rot
            var wave = 0
            if (root.hovered && root.ripple > 0 && root.ripple < 1) {
                var t = clamp((root.ripple - i * 0.06) / 0.58, 0, 1)
                wave = Math.sin(Math.PI * t)
            }
            ctx.globalAlpha = a * (0.55 + 0.45 * b) * (1 - 0.45 * wave)
            var ca = Math.cos(ang)
            var sa = Math.sin(ang)
            ctx.beginPath()
            ctx.moveTo(ca * r1, sa * r1)
            ctx.lineTo(ca * (r1 + len), sa * (r1 + len))
            ctx.stroke()
        }
        ctx.restore()
    }

    function drawWifi(ctx) {
        var anyOn = root.networkConnected || root.wifiEnabled || root.bluetooth || root.hotspot
        var baseA = anyOn ? 1 : 0.38
        var h = clamp(root.hoverAmt, 0, 1)
        var online = root.internetConnected
        var hasWifi = root.wifiConnected
        var wired = online && !hasWifi && !root.hotspot
        ctx.save()
        ctx.scale(1 + 0.05 * h, 1 + 0.05 * h)
        ctx.lineCap = "round"
        ctx.lineWidth = 1.7
        ctx.strokeStyle = paintColor(root.color, 1)
        ctx.fillStyle = paintColor(root.color, 1)

        if (wired) {
            var cx = 0
            var cy = -0.5
            var r = 8.2
            ctx.globalAlpha = baseA
            ctx.beginPath()
            ctx.arc(cx, cy, r, 0, Math.PI * 2)
            ctx.stroke()
            ctx.globalAlpha = baseA * 0.55
            ctx.beginPath()
            ctx.moveTo(cx, cy - r)
            ctx.lineTo(cx, cy + r)
            ctx.stroke()
            var dx = 3.4
            var hh = Math.sqrt(r * r - dx * dx)
            ctx.beginPath()
            ctx.moveTo(cx - dx, cy - hh)
            ctx.lineTo(cx - dx, cy + hh)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(cx + dx, cy - hh)
            ctx.lineTo(cx + dx, cy + hh)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(cx - r, cy)
            ctx.lineTo(cx + r, cy)
            ctx.stroke()
            ctx.globalAlpha = 1
            ctx.restore()
            return
        }

        var cx2 = 0
        var cy2 = 7.2
        var radii = [4.6, 9, 13.4]
        var arcA = baseA
        if (online && (hasWifi || root.hotspot))
            arcA = 1
        else if (!online && hasWifi)
            arcA = 0.6
        if (root.busy)
            arcA = 1

        ctx.globalAlpha = baseA
        ctx.beginPath()
        ctx.arc(0, cy2, 1.8, 0, Math.PI * 2)
        ctx.fill()

        for (var i = 0; i < 3; ++i) {
            var alpha = arcA
            var wave = 0
            if (root.hovered && root.ripple > 0 && root.ripple < 1) {
                var t = clamp((root.ripple - i * 0.13) / 0.74, 0, 1)
                wave = Math.sin(Math.PI * t)
            }
            alpha *= (1 - 0.65 * wave)
            if (root.busy) {
                var tt = (root.phase + i * 0.33) % 1
                alpha = 0.35 + 0.65 * (0.5 - 0.5 * Math.cos(tt * Math.PI * 2))
            }
            ctx.globalAlpha = alpha
            ctx.beginPath()
            ctx.arc(cx2, cy2, radii[i], -Math.PI * 0.75, -Math.PI * 0.25, false)
            ctx.stroke()
        }
        ctx.globalAlpha = 1

        if (!online && !root.hotspot) {
            ctx.globalAlpha = baseA
            ctx.beginPath()
            ctx.moveTo(-7.5, -7.5)
            ctx.lineTo(7.5, 8.5)
            ctx.stroke()
        }

        if (root.hotspot) {
            ctx.fillStyle = paintColor(root.accentColor, 1)
            ctx.globalAlpha = 1
            var br = 2.2 * (1 + 0.25 * h)
            ctx.beginPath()
            ctx.arc(7.8, 8.6, br, 0, Math.PI * 2)
            ctx.fill()
        } else if (hasWifi && !online) {
            ctx.fillStyle = paintColor(root.errorColor, 1)
            ctx.globalAlpha = 1
            ctx.beginPath()
            ctx.arc(7.8, 8.6, 2.0, 0, Math.PI * 2)
            ctx.fill()
        }
        ctx.globalAlpha = 1
        ctx.restore()
    }

    function drawBattery(ctx) {
        var avail = root.available && root.level >= 0
        var a = avail ? 1 : 0.38
        var pw = pulseWave()
        var low = avail && !root.charging && root.level <= 20
        var fillCol = root.charging ? root.accentColor : (low ? root.errorColor : root.color)
        ctx.save()
        var sc = 1 + 0.05 * pw
        ctx.scale(sc, sc)

        ctx.strokeStyle = paintColor(root.color, 1)
        ctx.fillStyle = paintColor(root.color, 1)
        ctx.globalAlpha = a
        ctx.lineWidth = 1.5
        roundRect(ctx, -10.5, -5.5, 20, 11, 3)
        ctx.stroke()
        roundRect(ctx, 10.2, -2.4, 1.6, 4.8, 0.8)
        ctx.fill()

        var lvl = avail ? clamp(root.batteryFill, 0, 1) : 0
        var maxW = 16
        var fw = Math.max(0, maxW * lvl)
        if (fw > 0.6) {
            ctx.fillStyle = paintColor(fillCol, 1)
            ctx.globalAlpha = a
            roundRect(ctx, -8.5, -3, fw, 6, Math.min(1.6, fw / 2))
            ctx.fill()
            if (!root.charging && root.hovered && root.ripple > 0 && root.ripple < 1) {
                var bandW2 = 3
                if (fw > bandW2 + 1) {
                    var sw = Math.sin(Math.PI * root.ripple)
                    var bandX2 = -8.5 + (fw - bandW2) * root.ripple
                    ctx.fillStyle = paintColor(root.color, 0.5 * sw)
                    roundRect(ctx, bandX2, -2.4, bandW2, 4.8, 1.2)
                    ctx.fill()
                }
            }
        }
        ctx.globalAlpha = 1
        ctx.restore()
    }

    function drawCharging(ctx) {
        // Static bolt only: breathing/hover scaling is a GPU transform on
        // glyphContent and the sweep band is the chargingSweep Shape overlay.
        boltPath(ctx)
        ctx.fillStyle = paintColor(root.accentColor, 1)
        ctx.fill()
    }

    function drawWebsearch(ctx) {
        var h = clamp(root.hoverAmt, 0, 1)
        var gx = -2.5
        var gy = -2.5
        var gr = 8.2
        ctx.save()
        ctx.scale(1 + 0.06 * h, 1 + 0.06 * h)

        // Hover orbit: faint ellipse + travelling accent dot (single pass).
        if (root.hovered && root.ripple > 0) {
            var tilt = -18 * Math.PI / 180
            ctx.save()
            ctx.translate(gx, gy)
            ctx.rotate(tilt)
            ctx.scale(1, 0.42)
            ctx.strokeStyle = paintColor(root.accentColor, 1)
            ctx.globalAlpha = 0.35
            ctx.lineWidth = 1.2
            ctx.beginPath()
            ctx.arc(0, 0, 9.6, 0, Math.PI * 2)
            ctx.stroke()
            ctx.restore()
            if (root.ripple < 1) {
                var ang = root.ripple * Math.PI * 2 - Math.PI * 0.75
                var ax = 9.6 * Math.cos(ang)
                var ay = 9.6 * 0.42 * Math.sin(ang)
                var ox = gx + ax * Math.cos(tilt) - ay * Math.sin(tilt)
                var oy = gy + ax * Math.sin(tilt) + ay * Math.cos(tilt)
                ctx.fillStyle = paintColor(root.accentColor, 1)
                ctx.globalAlpha = 1
                ctx.beginPath()
                ctx.arc(ox, oy, 1.9, 0, Math.PI * 2)
                ctx.fill()
            }
        }

        // Globe
        ctx.strokeStyle = paintColor(root.color, 1)
        ctx.globalAlpha = 1
        ctx.lineWidth = 1.6
        ctx.lineCap = "round"
        ctx.beginPath()
        ctx.arc(gx, gy, gr, 0, Math.PI * 2)
        ctx.stroke()
        ctx.globalAlpha = 0.55
        ctx.beginPath()
        ctx.moveTo(gx, gy - gr)
        ctx.lineTo(gx, gy + gr)
        ctx.stroke()
        var dx = 3.3
        var hh = Math.sqrt(gr * gr - dx * dx)
        ctx.beginPath()
        ctx.moveTo(gx - dx, gy - hh)
        ctx.lineTo(gx - dx, gy + hh)
        ctx.stroke()
        ctx.beginPath()
        ctx.moveTo(gx + dx, gy - hh)
        ctx.lineTo(gx + dx, gy + hh)
        ctx.stroke()
        ctx.beginPath()
        ctx.moveTo(gx - gr, gy)
        ctx.lineTo(gx + gr, gy)
        ctx.stroke()

        // Query-change glint along the equator.
        var pw = pulseWave()
        if (pw > 0.01) {
            ctx.globalAlpha = 0.55 + 0.45 * pw
            ctx.lineWidth = 1.6 + 0.8 * pw
            ctx.beginPath()
            ctx.moveTo(gx - gr, gy)
            ctx.lineTo(gx + gr, gy)
            ctx.stroke()
            ctx.lineWidth = 1.6
        }

        // Magnifier
        ctx.globalAlpha = 1
        ctx.lineWidth = 1.5
        ctx.beginPath()
        ctx.arc(6.2, 6.2, 3.1, 0, Math.PI * 2)
        ctx.stroke()
        ctx.beginPath()
        ctx.moveTo(8.4, 8.4)
        ctx.lineTo(10.7, 10.7)
        ctx.stroke()

        // Launch pulse ring
        if (root.launch > 0 && root.launch < 1) {
            var lr = 10 + 6 * root.launch
            ctx.strokeStyle = paintColor(root.accentColor, 1)
            ctx.globalAlpha = 0.35 * (1 - root.launch)
            ctx.lineWidth = 1.4
            ctx.beginPath()
            ctx.arc(-1, -1, lr, 0, Math.PI * 2)
            ctx.stroke()
            ctx.globalAlpha = 1
        }
        ctx.restore()
    }
}
