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
    property bool coverVisible: false
    property real coverAngle: 0
    property real coverOpacity: 1
    readonly property var bellEase: [0.65, 0.0, 0.35, 1.0]
    readonly property int slideDuration: 160

    function pageSource(name) {
        if (name === "settings")
            return "pages/SettingsPage.qml"
        if (name === "taskmgr")
            return "pages/TaskManagerPage.qml"
        if (name === "states")
            return "pages/StateStatsPage.qml"
        if (name === "lock")
            return "pages/LockPage.qml"
        if (name === "dyn")
            return "pages/DynSettingsPage.qml"
        if (name === "usage")
            return "pages/UsagePage.qml"
        if (name === "help")
            return "pages/HelpPage.qml"
        // 「附近」：原附近传输页面已并入附近（原离开一下）页面；旧入口仍指向同一页。
        if (name === "nearby" || name === "away")
            return "pages/AwayPage.qml"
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
        exitAnim.stop()
        coverInAnim.stop()
        coverOutAnim.stop()
    }

    function resetLoaders(name) {
        animating = false
        stopAnimations()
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
        stage.opacity = (App.pageCoverActive && !App.pageCoverOut && name !== "") ? 0 : 1
        coverVisible = false
        coverAngle = 0
        coverOpacity = 1
        activePage = name
    }

    function snapToActive() {
        animating = false
        stopAnimations()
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
        stage.opacity = 1
        coverVisible = false
    }

    // Back / close transition (settings, task manager, …): slide out to the
    // right and fade, then let C++ finish the hide/showStart.
    function playExit() {
        if (!win.visible || activePage === "" || App.reducedMotion) {
            App.finishPageBack()
            return
        }
        if (animating)
            snapToActive()
        var out = frontLoader()
        out.z = 1
        out.enabled = false
        animating = true
        exitX.target = out
        exitX.from = out.x
        exitX.to = Math.abs(win.width) * 0.12
        exitOpacity.target = out
        exitOpacity.from = out.opacity
        exitOpacity.to = 0
        exitAnim.restart()
    }

    function playEntrance() {
        if (animating || activePage === "" || App.reducedMotion)
            return
        var front = frontLoader()
        var dir = App.pageDirection >= 0 ? 1 : -1
        var offset = dir * win.width * 0.10
        stage.opacity = 1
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

    function playCoverIn() {
        if (animating || activePage === "" || !App.pageCoverActive || App.pageCoverOut)
            return
        if (App.reducedMotion) {
            stage.opacity = 1
            coverVisible = false
            App.finishPageCoverIn()
            return
        }
        var front = frontLoader()
        front.z = 1
        front.visible = true
        front.enabled = false
        front.x = 0
        front.opacity = 1
        stage.opacity = 0
        coverAngle = 0
        coverOpacity = 1
        coverVisible = true
        animating = true
        coverInPage.target = stage
        coverInPage.from = 0
        coverInPage.to = 1
        coverInAngle.target = win
        coverInAngle.from = 0
        coverInAngle.to = -105
        coverInFade.from = 1
        coverInFade.to = 0
        coverInAnim.restart()
    }

    function playCoverOut() {
        if (animating || activePage === "" || !App.pageCoverActive || !App.pageCoverOut)
            return
        if (App.reducedMotion) {
            App.finishPageCoverOut()
            return
        }
        var front = frontLoader()
        front.z = 1
        front.visible = true
        front.enabled = false
        stage.opacity = 1
        coverAngle = -105
        coverOpacity = 0
        coverVisible = true
        animating = true
        coverOutPage.target = stage
        coverOutPage.from = 1
        coverOutPage.to = 0
        coverOutAngle.target = win
        coverOutAngle.from = -105
        coverOutAngle.to = 0
        coverOutFade.from = 0
        coverOutFade.to = 1
        coverOutAnim.restart()
    }

    function finishCoverIn() {
        animating = false
        coverVisible = false
        coverOpacity = 0
        coverAngle = 0
        stage.opacity = 1
        var front = frontLoader()
        front.x = 0
        front.opacity = 1
        front.z = 1
        front.visible = true
        front.enabled = true
        if (App.pageCoverActive && !App.pageCoverOut)
            App.finishPageCoverIn()
        win.contentItem.forceActiveFocus()
    }

    function finishCoverOut() {
        animating = false
        coverVisible = false
        var front = frontLoader()
        front.enabled = true
        App.finishPageCoverOut()
    }

    function switchTo(name) {
        if (name === activePage)
            return
        if (name === "") {
            resetLoaders("")
            return
        }
        if (App.pageCoverActive && !App.pageCoverOut) {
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
        stage.opacity = 1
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
        id: exitAnim
        NumberAnimation {
            id: exitX
            property: "x"
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: exitOpacity
            property: "opacity"
            duration: 150
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: {
            if (win.animating) {
                win.animating = false
                App.finishPageBack()
            }
        }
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
        id: coverInAnim
        NumberAnimation {
            id: coverInPage
            property: "opacity"
            duration: 180
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: coverInAngle
            property: "coverAngle"
            duration: 220
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        SequentialAnimation {
            PauseAnimation { duration: 110 }
            NumberAnimation {
                id: coverInFade
                target: win
                property: "coverOpacity"
                from: 1
                to: 0
                duration: 110
                easing.type: Easing.BezierSpline
                easing.bezierCurve: win.bellEase
            }
        }
        onFinished: if (win.animating)
            win.finishCoverIn()
    }

    ParallelAnimation {
        id: coverOutAnim
        NumberAnimation {
            id: coverOutPage
            property: "opacity"
            duration: 170
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: coverOutAngle
            property: "coverAngle"
            duration: 210
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        NumberAnimation {
            id: coverOutFade
            property: "coverOpacity"
            duration: 160
            easing.type: Easing.BezierSpline
            easing.bezierCurve: win.bellEase
        }
        onFinished: if (win.animating)
            win.finishCoverOut()
    }

    onVisibleChanged: {
        if (visible) {
            if (App.pageCoverActive && !App.pageCoverOut)
                playCoverIn()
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
        function onPageCoverChanged() {
            if (App.pageCoverActive && App.pageCoverOut && win.visible && win.activePage !== "")
                win.playCoverOut()
        }
    }

    Component.onCompleted: {
        if ((App.page || "") !== "")
            win.resetLoaders(App.page)
    }

    Shortcut {
        sequence: "Esc"
        context: Qt.ApplicationShortcut
        // FeelPage owns Esc (fullscreen / drawer / rebindable action).
        // AwayPage owns Esc too (walk back through its sub-pages first).
        enabled: win.visible && App.page !== "" && App.page !== "feel"
                 && App.page !== "away" && App.page !== "nearby" && !win.animating
        onActivated: App.pageBack()
    }

    Rectangle {
        id: stage
        anchors.fill: parent
        color: Expressive.surfaceLight
        clip: true
        opacity: 1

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

    Rectangle {
        id: cover
        x: App.pageCover.x !== undefined ? App.pageCover.x : 0
        y: App.pageCover.y !== undefined ? App.pageCover.y : 0
        width: App.pageCover.w !== undefined ? App.pageCover.w : 0
        height: App.pageCover.h !== undefined ? App.pageCover.h : 0
        radius: App.pageCover.radius !== undefined ? App.pageCover.radius : 0
        color: App.pageCover.color !== undefined ? App.pageCover.color : Expressive.surfaceLight
        visible: win.coverVisible
        opacity: win.coverOpacity
        z: 5
        transform: Rotation {
            origin.x: 0
            origin.y: cover.height / 2
            axis { x: 0; y: 1; z: 0 }
            angle: win.coverAngle
        }

        TenderText {
            role: "titleMedium"
            anchors.left: parent.left
            anchors.leftMargin: 20
            anchors.top: parent.top
            anchors.topMargin: 18
            text: App.pageCover.title !== undefined ? App.pageCover.title : ""
            color: Expressive.content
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

}
