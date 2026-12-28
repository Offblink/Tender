import QtQuick
import Tender

// Clickable settings row used for sub-pages, tool entries and search results.
Item {
    id: root
    property string title: ""
    property string subtitle: ""
    property string iconName: ""
    property string metaText: ""
    property bool showArrow: true
    readonly property bool hovered: rowMouse.containsMouse
    signal clicked()

    width: parent ? parent.width : 0
    height: 64

    Rectangle {
        id: bg
        anchors.fill: parent
        radius: Expressive.shapeLg
        color: rowMouse.containsMouse
            ? Expressive.surfaceContainerHighLight
            : Expressive.surfaceContainerLowLight
        border.width: 1
        border.color: rowMouse.containsMouse
            ? Expressive.withAlpha(TenderTheme.accentColor, 0.5)
            : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)
        scale: rowMouse.pressed ? 0.997 : (rowMouse.containsMouse ? 1.004 : 1.0)

        Behavior on color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }
        Behavior on border.color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }
        Behavior on scale {
            enabled: !TenderTheme.reducedMotion
            NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
        }
    }

    Icon {
        id: iconItem
        visible: root.iconName.length > 0
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        name: root.iconName
        size: 18
        color: rowMouse.containsMouse ? TenderTheme.accentColor : Expressive.contentVariant
    }

    Column {
        anchors.left: iconItem.visible ? iconItem.right : parent.left
        anchors.leftMargin: iconItem.visible ? 14 : 16
        anchors.right: rightRow.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        TenderText {
            width: parent.width
            role: "body"
            text: root.title
            color: Expressive.contentLight
            font.weight: 500
            elide: Text.ElideRight
        }
        TenderText {
            width: parent.width
            visible: root.subtitle.length > 0
            role: "caption"
            text: root.subtitle
            color: Expressive.contentVariantLight
            elide: Text.ElideRight
        }
    }

    Row {
        id: rightRow
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8

        TenderText {
            visible: root.metaText.length > 0
            anchors.verticalCenter: parent.verticalCenter
            role: "caption"
            text: root.metaText
            color: Expressive.contentVariantLight
        }
        Text {
            visible: root.showArrow
            anchors.verticalCenter: parent.verticalCenter
            text: "\u203A"
            color: rowMouse.containsMouse ? Expressive.primaryLight : Expressive.contentVariantLight
            font.family: Expressive.fontFamily
            font.pixelSize: 20
            transform: Translate {
                x: rowMouse.containsMouse ? 4 : 0
                Behavior on x {
                    enabled: !TenderTheme.reducedMotion
                    NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
                }
            }
            Behavior on color {
                ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
            }
        }
    }

    MouseArea {
        id: rowMouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
