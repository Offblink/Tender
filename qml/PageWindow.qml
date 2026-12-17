import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "pageWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: Expressive.surfaceLight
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

    function switchTo(name) {
        if (name === activePage)
            return
        if (name === "") {
            resetLoaders("")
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

    onVisibleChanged: {
        if (visible) {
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
    }

    Component.onCompleted: {
        if ((App.page || "") !== "")
            win.resetLoaders(App.page)
    }

    Rectangle {
        anchors.fill: parent
        color: Expressive.surfaceLight
        clip: true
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

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: App.pageBack()
    }
}
