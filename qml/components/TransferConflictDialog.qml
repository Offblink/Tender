import QtQuick
import Tender

// Tender conflict dialog for same-name copy/move/rename conflicts.
// Never uses Shell conflict UI. Options come from Transfer.conflictInfo:
//   copy/move: replace | keepBoth | skip | allKeepBoth
//   rename:    replace | cancel
Item {
    id: root
    property var info: ({})
    property bool open: false
    signal chosen(string policy)

    visible: open
    z: 1000

    readonly property bool renameConflict: info && info.type === "renameConflict"

    function labelFor(policy) {
        switch (policy) {
        case "replace": return "替换"
        case "keepBoth": return "保留两者"
        case "skip": return "跳过"
        case "allKeepBoth": return "全部应用"
        case "cancel": return "取消"
        default: return policy
        }
    }

    Shortcut {
        sequence: "Esc"
        enabled: root.open
        onActivated: root.chosen(root.renameConflict ? "cancel" : "skip")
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
                text: root.renameConflict ? "名称已存在" : "目标位置已有同名项目"
                wrapMode: Text.Wrap
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.subtitle.size
                font.weight: Expressive.type.subtitle.weight
            }

            Text {
                width: parent.width
                wrapMode: Text.Wrap
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
                text: (root.info && root.info.sourceName ? root.info.sourceName : "")
                    + "  →  " + (root.info && root.info.targetName ? root.info.targetName : "")
            }

            Text {
                width: parent.width
                elide: Text.ElideMiddle
                text: root.info && root.info.targetPath ? root.info.targetPath : ""
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }

            Text {
                visible: !root.renameConflict
                width: parent.width
                wrapMode: Text.Wrap
                text: root.renameConflict
                    ? ""
                    : "「替换」覆盖目标文件；「保留两者」自动创建 name (2)；「全部应用」将对本次剩余同名冲突均保留两者。"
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
                            buttonRole: modelData === "replace" ? 1 : 2
                            onClicked: root.chosen(modelData)
                        }
                    }
                }
            }
        }
    }
}
