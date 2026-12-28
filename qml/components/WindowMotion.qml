import QtQuick
import Tender

// Surface fade + scale motion shared by frameless windows.
//
//   WindowMotion {
//       id: motion
//       target: surface
//       openDuration: 280
//       closeDuration: 180
//       onCloseFinished: App.finishCloseFileWindow(win)
//       onMinimizeFinished: { win.minimizeRequested = false; win.showMinimized() }
//   }
//   function playOpen(resume) { motion.playOpen(resume) }
//   function playClose() { motion.playClose() }
//   function playMinimize() { win.minimizeRequested = true; motion.playMinimize() }
QtObject {
    id: wm
    property Item target: null
    property int openDuration: 280
    property int resumeDuration: 200
    property int closeDuration: 180
    property int minimizeDuration: 160
    property real restoreScale: 0.97
    property int activeOpenDuration: openDuration

    signal closeFinished()
    signal minimizeFinished()

    function stop() {
        openAnim.stop()
        closeAnim.stop()
        minimizeAnim.stop()
    }

    function playOpen(resume) {
        stop()
        if (!target)
            return
        if (TenderTheme.reducedMotion) {
            target.opacity = 1
            target.scale = 1
            return
        }
        if (!resume) {
            target.opacity = 0
            target.scale = wm.restoreScale
        }
        activeOpenDuration = resume ? wm.resumeDuration : wm.openDuration
        openAnim.start()
    }

    function playClose() {
        openAnim.stop()
        minimizeAnim.stop()
        if (!target)
            return
        if (TenderTheme.reducedMotion) {
            wm.closeFinished()
            return
        }
        closeAnim.start()
    }

    function playMinimize() {
        openAnim.stop()
        closeAnim.stop()
        if (!target)
            return
        if (TenderTheme.reducedMotion) {
            wm.minimizeFinished()
            return
        }
        minimizeAnim.start()
    }

    // Snap the surface to its hidden state (e.g. window minimized by the shell).
    function snapHidden() {
        stop()
        if (!target)
            return
        target.opacity = 0
        target.scale = wm.restoreScale
    }

    property ParallelAnimation openAnim: ParallelAnimation {
        NumberAnimation {
            target: wm.target
            property: "opacity"
            to: 1
            duration: wm.activeOpenDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: wm.target
            property: "scale"
            to: 1
            duration: wm.activeOpenDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
    }

    property ParallelAnimation closeAnim: ParallelAnimation {
        NumberAnimation {
            target: wm.target
            property: "opacity"
            to: 0
            duration: wm.closeDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: wm.target
            property: "scale"
            to: wm.restoreScale
            duration: wm.closeDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        onFinished: {
            if (wm.target && wm.target.opacity < 0.05)
                wm.closeFinished()
        }
    }

    property ParallelAnimation minimizeAnim: ParallelAnimation {
        NumberAnimation {
            target: wm.target
            property: "opacity"
            to: 0
            duration: wm.minimizeDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        NumberAnimation {
            target: wm.target
            property: "scale"
            to: wm.restoreScale
            duration: wm.minimizeDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
        onFinished: wm.minimizeFinished()
    }
}
