import QtQuick
import Tender

// Settings row: label (+ optional subtitle) with a Toggle on the right.
Item {
    id: row
    property string label: ""
    property string subtitle: ""
    property bool checked: false
    readonly property bool hovered: rowHover.hovered
    signal toggled(bool checked)

    width: parent ? parent.width : 0
    height: subtitle.length > 0 ? 68 : 60

    HoverHandler {
        id: rowHover
    }

    Rectangle {
        anchors.fill: parent
        radius: Expressive.shapeLg
        color: row.hovered
            ? Expressive.surfaceContainerHighLight
            : Expressive.surfaceContainerLowLight
        border.width: 1
        border.color: row.hovered
            ? Expressive.withAlpha(TenderTheme.accentColor, 0.5)
            : Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

        Behavior on color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }
        Behavior on border.color {
            ColorAnimation { duration: TenderTheme.ms(Expressive.motionExpressiveFastEffects) }
        }
    }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: 16
        anchors.right: toggle.left
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2

        TenderText {
            width: parent.width
            text: row.label
            role: "bodyMedium"
            wrapMode: Text.Wrap
            color: Expressive.content
        }
        TenderText {
            width: parent.width
            visible: row.subtitle.length > 0
            text: row.subtitle
            role: "caption"
            wrapMode: Text.Wrap
            color: Expressive.contentVariant
        }
    }

    Toggle {
        id: toggle
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        checked: row.checked
        onToggled: (c) => row.toggled(c)
    }
}
