import QtQuick
import Tender

// Reveal-property motion shared by top-level popups whose visuals are driven
// by a 0..1 `reveal` progress value on the Window, optionally with a
// secondary content fade + lift (flyout / tray menu).
//
//   RevealMotion {
//       id: motion
//       host: win
//       animateContent: true
//       lift: 14
//       openRevealDuration: 170
//       closeRevealDuration: 140
//       openContentDuration: 140
//       closeContentDuration: 110
//       openLiftDuration: 170
//       onCloseFinished: if (App.flyoutClosing) App.finishFlyoutClose()
//   }
QtObject {
    id: wm
    property var host: null
    property bool animateContent: false
    property real lift: 0
    property int openRevealDuration: 180
    property int closeRevealDuration: 150
    property int openContentDuration: 140
    property int closeContentDuration: 110
    property int openLiftDuration: 160
    property int contentRevealDuration: 140
    property int liftDuration: 160
    property var openCurve: [0.65, 0.0, 0.35, 1.0]
    property var closeCurve: [0.65, 0.0, 0.35, 1.0]

    readonly property bool openRunning: openAnim.running

    signal closeFinished()

    function stop() {
        openAnim.stop()
        closeAnim.stop()
        contentOpenAnim.stop()
        contentCloseAnim.stop()
        contentRevealAnim.stop()
    }

    function playOpen(reset) {
        stop()
        if (!host)
            return
        if (TenderTheme.reducedMotion) {
            host.reveal = 1
            if (animateContent) {
                host.contentOpacity = 1
                host.contentLift = 0
            }
            return
        }
        if (reset) {
            host.reveal = 0
            if (animateContent) {
                host.contentOpacity = 0
                host.contentLift = lift
            }
        }
        openAnim.restart()
        if (animateContent)
            contentOpenAnim.restart()
    }

    function playClose() {
        openAnim.stop()
        contentOpenAnim.stop()
        contentRevealAnim.stop()
        if (!host)
            return
        if (TenderTheme.reducedMotion) {
            host.reveal = 0
            if (animateContent) {
                host.contentOpacity = 0
                host.contentLift = lift
            }
            wm.closeFinished()
            return
        }
        closeAnim.restart()
        if (animateContent)
            contentCloseAnim.restart()
    }

    // Re-play the inner content fade + lift (e.g. when the flyout switches page).
    function playContentReveal() {
        if (!host)
            return
        if (TenderTheme.reducedMotion) {
            if (animateContent) {
                host.contentOpacity = 1
                host.contentLift = 0
            }
            return
        }
        contentRevealAnim.stop()
        if (animateContent) {
            host.contentOpacity = 0
            host.contentLift = lift
        }
        contentRevealAnim.restart()
    }

    function reset() {
        stop()
        if (!host)
            return
        host.reveal = 0
        if (animateContent) {
            host.contentOpacity = 0
            host.contentLift = lift
        }
    }

    property NumberAnimation openAnim: NumberAnimation {
        target: wm.host
        property: "reveal"
        to: 1
        duration: wm.openRevealDuration
        easing.type: Easing.BezierSpline
        easing.bezierCurve: wm.openCurve
    }

    property NumberAnimation closeAnim: NumberAnimation {
        target: wm.host
        property: "reveal"
        to: 0
        duration: wm.closeRevealDuration
        easing.type: Easing.BezierSpline
        easing.bezierCurve: wm.closeCurve
        onFinished: {
            if (wm.host && wm.host.reveal < 0.05)
                wm.closeFinished()
        }
    }

    property ParallelAnimation contentOpenAnim: ParallelAnimation {
        NumberAnimation {
            target: wm.host
            property: "contentOpacity"
            to: 1
            duration: wm.openContentDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: wm.openCurve
        }
        NumberAnimation {
            target: wm.host
            property: "contentLift"
            to: 0
            duration: wm.openLiftDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: wm.openCurve
        }
    }

    property ParallelAnimation contentCloseAnim: ParallelAnimation {
        NumberAnimation {
            target: wm.host
            property: "contentOpacity"
            to: 0
            duration: wm.closeContentDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: wm.closeCurve
        }
    }

    property ParallelAnimation contentRevealAnim: ParallelAnimation {
        NumberAnimation {
            target: wm.host
            property: "contentOpacity"
            to: 1
            duration: wm.contentRevealDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: wm.openCurve
        }
        NumberAnimation {
            target: wm.host
            property: "contentLift"
            to: 0
            duration: wm.liftDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: wm.openCurve
        }
    }
}
