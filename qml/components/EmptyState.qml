import QtQuick
import Tender

// Empty-state column: title, optional subtitle and two pill actions with icons.
Column {
    id: emptyRoot
    property string title: ""
    property string subtitle: ""
    property string primaryText: "打开文件"
    property string secondaryText: "打开文件夹"
    property string primaryIcon: "openFile"
    property string secondaryIcon: "openFolder"
    signal primaryClicked()
    signal secondaryClicked()
    spacing: 14

    component EmptyAction: Rectangle {
        id: sa
        property string text: ""
        property string icon: ""
        property int role: 0
        signal clicked()
        implicitWidth: saRow.implicitWidth + 32
        implicitHeight: 40
        radius: Expressive.shapeFull
        opacity: enabled ? 1.0 : 0.4
        color: sa.role === 1 ? TenderTheme.accentColor
                             : (saMouse.pressed ? Expressive.surfaceContainerHighest
                                : (saMouse.containsMouse ? Expressive.surfaceContainerHigh : Expressive.surfaceContainerLow))
        border.width: sa.role === 1 ? 0 : 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.55)

        Row {
            id: saRow
            anchors.centerIn: parent
            spacing: 8
            FeelIcon {
                anchors.verticalCenter: parent.verticalCenter
                width: 18
                height: 18
                kind: sa.icon
                color: sa.role === 1 ? TenderTheme.accentInk : Expressive.content
            }
            TenderText {
                anchors.verticalCenter: parent.verticalCenter
                text: sa.text
                role: "labelLarge"
                color: sa.role === 1 ? TenderTheme.accentInk : Expressive.content
                font.weight: 600
            }
        }
        MouseArea {
            id: saMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: sa.clicked()
        }
    }

    TenderText {
        anchors.horizontalCenter: parent.horizontalCenter
        text: emptyRoot.title
        role: "subtitle"
        color: Expressive.content
    }
    TenderText {
        anchors.horizontalCenter: parent.horizontalCenter
        visible: emptyRoot.subtitle.length > 0
        width: Math.min(implicitWidth, emptyRoot.parent ? emptyRoot.parent.width - 48 : implicitWidth)
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: emptyRoot.subtitle
        role: "bodyMedium"
        color: Expressive.contentVariant
    }
    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 10
        EmptyAction {
            text: emptyRoot.primaryText
            icon: emptyRoot.primaryIcon
            role: 1
            onClicked: emptyRoot.primaryClicked()
        }
        EmptyAction {
            text: emptyRoot.secondaryText
            icon: emptyRoot.secondaryIcon
            role: 0
            onClicked: emptyRoot.secondaryClicked()
        }
    }
}
