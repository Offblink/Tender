import QtQuick
import Wag

Rectangle {
    id: page
    color: Expressive.surfaceLight

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        topMargin: 32
        bottomMargin: 32
        leftMargin: 48
        rightMargin: 48
        model: App.apps
        spacing: 0

        header: PageHeader {
            width: list.width
            title: "全部应用"
            subtitle: App.apps.length + " 个应用"
            showBack: true
            onBackClicked: App.closePage()
            Item { width: 1; height: 12 }
        }

        delegate: ListRow {
            width: list.width
            title: modelData.name
            subtitle: modelData.group
            iconSource: modelData.iconKey.length > 0
                ? "image://icon/" + modelData.iconKey : ""
            onClicked: App.launchApp(modelData.appId)
            onRightClicked: (gx, gy) => App.showContextMenu("app", modelData.appId, Math.round(gx), Math.round(gy))
        }
    }

    ScrollBar {
        target: list
        anchors.top: parent.top
        anchors.topMargin: 32
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 32
        anchors.right: parent.right
        anchors.rightMargin: 16
    }
}
