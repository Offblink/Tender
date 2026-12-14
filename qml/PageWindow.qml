import QtQuick
import QtQuick.Window
import ElevenToEight

Window {
    id: win
    objectName: "pageWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: Expressive.surfaceLight
    visibility: Window.Hidden

    Rectangle {
        anchors.fill: parent
        color: Expressive.surfaceLight

        Loader {
            id: loader
            anchors.fill: parent
            source: {
                if (App.page === "settings")
                    return "pages/SettingsPage.qml"
                if (App.page === "applist")
                    return "pages/AppListPage.qml"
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
