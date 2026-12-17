import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "pageWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: Expressive.surfaceLight
    visibility: Window.Hidden

    Rectangle {
        anchors.fill: parent
        color: Expressive.surfaceLight
        Keys.onEscapePressed: App.closePage()

        Loader {
            id: loader
            anchors.fill: parent
            source: {
                if (App.page === "settings")
                    return "pages/SettingsPage.qml"
                if (App.page === "applist")
                    return "pages/AppListPage.qml"
                if (App.page === "taskmgr")
                    return "pages/TaskManagerPage.qml"
                if (App.page === "states")
                    return "pages/StateStatsPage.qml"
                if (App.page === "lock")
                    return "pages/LockPage.qml"
                if (App.page === "dyn")
                    return "pages/DynSettingsPage.qml"
                if (App.page === "unlock")
                    return "pages/UnlockSettingsPage.qml"
                if (App.page === "usage")
                    return "pages/UsagePage.qml"
                return ""
            }
        }
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: App.closePage()
    }

    onActiveChanged: {
        if (active)
            win.contentItem.forceActiveFocus()
    }
}
