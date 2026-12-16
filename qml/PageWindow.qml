import QtQuick
import QtQuick.Window
import Wag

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
                if (App.page === "schedule")
                    return "pages/ScheduleStatsPage.qml"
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
