import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "pageWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden

    property string activePage: ""
    property bool animating: false
    property bool frontIsA: true
    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    readonly property int slideDuration: 160

    function pageSource(name) {
        if (name === "settings")
            return "pages/SettingsPage.qml"
        if (name === "applist")
            return "pages/AppListPage.qml"
        if (name === "taskmgr")
            return "pages/TaskManagerPage.qml"
        if (name === "states")
            return "pages/StateStatsPage.qml"
        if (name === "lock")
            return "pages/LockPage.qml"
        if (name === "dyn")
            return "pages/DynSettingsPage.qml"
        if (name === "unlock")
            return "pages/UnlockSettingsPage.qml"
        if (name === "usage")
            return "pages/UsagePage.qml"
        return ""
    }

    function frontLoader() {
        return frontIsA ? loaderA : loaderB
    }

    function backLoader() {
        return frontIsA ? loaderB : loaderA
    }

    function stopAnimations() {
        slideAnim.stop()
        entranceAnim.stop()
        zoomInAnim.stop()
        zoomOutAnim.stop()
    }

    function snapStageIdentity() {
        stage.x = 0
        stage.y = 0
        stageScale.xScale = 1
        stageScale.yScale = 1
        stage.opacity = 1
    }

    function resetLoaders(name) {
        animating = false
        stopAnimations()
        snapStageIdentity()
        var front = frontLoader()
        var back = backLoader()
        back.source = ""
        back.visible = false
        back.enabled = false
        back.x = 0
        back.opacity = 0
        back.z = 0
        front.source = pageSource(name)
        front.visible = name !== ""
        front.enabled = name !== ""
        front.x = 0
        front.opacity = 1
        front.z = 1
        activePage = name
    }

    function snapToActive() {
        animating = false
        stopAnimations()
        snapStageIdentity()
        var front = frontLoader()
        var back = backLoader()
        front.x = 0
        front.opacity = 1
        front.visible = activePage !== ""
        front.enabled = activePage !== ""
        front.z = 1
        back.source = ""
        back.visible = false
        back.enabled = false
        back.x = 0
        back.opacity = 0
        back.z = 0
    }

    function playEntrance() {
        if (animating || activePage === "" || App.reducedMotion)
            return
        var front = frontLoader()
        var dir = App.pageDirection >= 0 ? 1 : -1
        var offset = dir * win.width * 0.10
        front.z = 1
        front.visible = true
        front.enabled = false
        front.x = offset
        front.opacity = 0
        animating = true
        entranceX.target = front
        entranceX.from = offset
        entranceX.to = 0
        entranceOpacity.target = front
        entranceOpacity.from = 0
        entranceOpacity.to = 1
        entranceAnim.restart()
    }

    function playZoomIn() {
        if (animating || activePage === "" || !App.pageZooming || App.pageZoomOut)
            return
        if (App.reducedMotion) {
            snapToActive()
            App.finishPageZoomIn()
            return
        }
        var w = Math.max(1, win.width)
        var h = Math.max(1, win.height)
        var front = frontLoader()
        front.z = 1
        front.visible = true
        front.enabled = false
        front.x = 0
        front.opacity = 1
        stage.x = App.pageZoomX
        stage.y = App.pageZoomY
        stageScale.xScale = Math.max(0.01, App.pageZoomW / w)
        stageScale.yScale = Math.max(0.01, App.pageZoomH / h)
        stage.opacity = 1
        animating = true
        zoomInX.target = stage
        zoomInX.from = stage.x
        zoomInX.to = 0
        zoomInY.target = stage
        zoomInY.from = stage.y
        zoomInY.to = 0
        zoomInSX.target = stageScale
        zoomInSX.from = stageScale.xScale
        zoomInSX.to = 1
        zoomInSY.target = stageScale
        zoomInSY.from = stageScale.yScale
        zoomInSY.to = 1
        zoomInAnim.restart()
    }

    function playZoomOut() {
        if (animating || activePage === "" || !App.pageZooming || !App.pageZoomOut)
            return
        if (App.reducedMotion) {
            App.finishPageZoomOut()
            return
        }
        var w = Math.max(1, win.width)
        var h = Math.max(1, win.height)
        var front = frontLoader()
        front.z = 1
        front.visible = true
        front.enabled = false
        front.x = 0
        front.opacity = 1
        stage.x = 0
        stage.y = 0
        stageScale.xScale = 1
        stageScale.yScale = 1
        stage.opacity = 1
        animating = true
        zoomOutX.target = stage
        zoomOutX.from = 0
        zoomOutX.to = App.pageZoomX
        zoomOutY.target = stage
        zoomOutY.from = 0
        zoomOutY.to = App.pageZoomY
        zoomOutSX.target = stageScale
        zoomOutSX.from = 1
        zoomOutSX.to = Math.max(0.01, App.pageZoomW / w)
        zoomOutSY.target = stageScale
        zoomOutSY.from = 1
        zoomOutSY.to = Math.max(0.01, App.pageZoomH / h)
        zoomOutAnim.restart()
    }

    function finishZoom() {
        snapToActive()
        if (App.pageZooming) {
            if (App.pageZoomOut)
                App.finishPageZoomOut()
            else
                App.finishPageZoomIn()
        }
        win.contentItem.forceActiveFocus()
    }

    function switchTo(name) {
        if (name === activePage)
            return
        if (name === "") {
            resetLoaders("")
            return
        }
        if (App.pageZooming && !App.pageZoomOut) {
            resetLoaders(name)
            return
        }
        if (!win.visible || activePage === "" || App.reducedMotion) {
            resetLoaders(name)
            return
        }
        if (animating)
            snapToActive()
        var dir = App.pageDirection >= 0 ? 1 : -1
        var out = frontLoader()
        var inn = backLoader()
        var offset = dir * win.width * 0.18
        frontIsA = !frontIsA
        inn.source = pageSource(name)
        inn.visible = true
        inn.enabled = false
        inn.z = 1
        inn.x = offset
        inn.opacity = 0
        out.z = 0
        out.enabled = false
        out.x = 0
        out.opacity = 1
        activePage = name
        animating = true
        slideOutX.target = out
        slideOutX.from = 0
        slideOutX.to = -offset * 0.6
        slideOutOpacity.target = out
        slideOutOpacity.from = 1
        slideOutOpacity.to = 0
        slideInX.target = inn
        slideInX.from = offset
        slideInX.to = 0
        slideInOpacity.target = inn
        slideInOpacity.from = 0
        slideInOpacity.to = 1
        slideAnim.restart()
    }

    ParallelAnimation {
        id: slideAnim
        NumberAnimation {
            id: slideOutX
            property: "x"
            duration: win.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: slideOutOpacity
            property: "opacity"
            duration: win.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: slideInX
            property: "x"
            duration: win.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: slideInOpacity
            property: "opacity"
            duration: win.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (win.animating)
            win.snapToActive()
    }

    ParallelAnimation {
        id: entranceAnim
        NumberAnimation {
            id: entranceX
            property: "x"
            duration: win.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: entranceOpacity
            property: "opacity"
            duration: win.slideDuration
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (win.animating)
            win.snapToActive()
    }

    ParallelAnimation {
        id: zoomInAnim
        NumberAnimation {
            id: zoomInX
            property: "x"
            duration: 200
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: zoomInY
            property: "y"
            duration: 200
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: zoomInSX
            property: "xScale"
            duration: 200
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: zoomInSY
            property: "yScale"
            duration: 200
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (win.animating)
            win.finishZoom()
    }

    ParallelAnimation {
        id: zoomOutAnim
        NumberAnimation {
            id: zoomOutX
            property: "x"
            duration: 170
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: zoomOutY
            property: "y"
            duration: 170
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: zoomOutSX
            property: "xScale"
            duration: 170
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: zoomOutSY
            property: "yScale"
            duration: 170
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (win.animating)
            win.finishZoom()
    }

    onVisibleChanged: {
        if (visible) {
            if (App.pageZooming && !App.pageZoomOut)
                playZoomIn()
            else
                playEntrance()
        } else if (activePage !== "") {
            resetLoaders("")
        }
    }

    onActiveChanged: {
        if (active)
            win.contentItem.forceActiveFocus()
    }

    Connections {
        target: App
        function onPageChanged() {
            win.switchTo(App.page || "")
        }
        function onPageTransitionChanged() {
            if (App.pageZooming && App.pageZoomOut && win.visible && win.activePage !== "")
                win.playZoomOut()
            else if (App.pageZooming && !App.pageZoomOut && win.visible
                     && win.activePage !== "" && !win.animating)
                win.playZoomIn()
        }
    }

    Component.onCompleted: {
        if ((App.page || "") !== "")
            win.resetLoaders(App.page)
    }

    Rectangle {
        id: stage
        x: 0
        y: 0
        width: win.width
        height: win.height
        color: Expressive.surfaceLight
        clip: true
        transform: Scale {
            id: stageScale
            origin.x: 0
            origin.y: 0
            xScale: 1
            yScale: 1
        }
        Keys.onEscapePressed: App.pageBack()

        Loader {
            id: loaderA
            width: parent.width
            height: parent.height
            x: 0
            y: 0
            visible: false
            enabled: false
        }

        Loader {
            id: loaderB
            width: parent.width
            height: parent.height
            x: 0
            y: 0
            visible: false
            enabled: false
        }
    }

    MouseArea {
        anchors.fill: parent
        z: 10
        visible: win.animating
        enabled: win.animating
        acceptedButtons: Qt.AllButtons
        hoverEnabled: true
        preventStealing: true
        onWheel: function(wheel) {
            wheel.accepted = true
        }
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: App.pageBack()
    }
}
