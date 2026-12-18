import QtQuick
import Tender

// Tender error dialog for transfer failures (copy busy/permission, disk full,
// invalid name, network errors…). Never uses Shell error dialogs.
Item {
    id: root
    property var info: ({})
    property bool open: false
    signal chosen(string choice)

    visible: open
    z: 1000

    function labelFor(choice) {
        switch (choice) {
        case "retry": return "重试"
        case "skip": return "跳过"
        case "skipAll": return "全部跳过"
        case "cancel": return "取消"
        default: return choice
        }
    }

    Shortcut {
        sequence: "Esc"
        enabled: root.open
        onActivated: root.chosen("cancel")
    }

    Rectangle {
        anchors.fill: parent
        color: Expressive.withAlpha(Expressive.contentLight, 0.45)

        MouseArea {
            anchors.fill: parent
            onClicked: {}
        }
    }

    Rectangle {
        id: card
        width: 500
        height: column.implicitHeight + 48
        anchors.centerIn: parent
        radius: Expressive.shapeXl
        color: Expressive.surfaceContainerHigh
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)

        Column {
            id: column
            x: 24
            y: 24
            width: card.width - 48
            spacing: 10

            Text {
                width: parent.width
                text: "操作失败"
                wrapMode: Text.Wrap
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.subtitle.size
                font.weight: Expressive.type.subtitle.weight
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: root.info && root.info.message ? root.info.message : "未知错误"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                width: parent.width
                elide: Text.ElideMiddle
                visible: !!(root.info && root.info.path)
                text: root.info && root.info.path ? root.info.path : ""
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: "「取消」将停止当前任务；源文件不会被删除，已复制的半成品会被清理。"
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Item {
                width: parent.width
                height: 44

                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8

                    Repeater {
                        model: root.info && root.info.options ? root.info.options : []

                        delegate: Button {
                            required property var modelData
                            text: root.labelFor(modelData)
                            buttonRole: modelData === "retry" ? 1 : 2
                            onClicked: root.chosen(modelData)
                        }
                    }
                }
            }
        }
    }
}
