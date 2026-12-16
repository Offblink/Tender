import QtQuick
import QtQuick.Window
import Wag

Window {
    id: win
    objectName: "runWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 560
    height: 100

    onVisibleChanged: {
        if (visible) {
            input.text = App.runQuery
            input.forceActiveFocus()
            input.selectAll()
        }
    }

    onActiveChanged: {
        if (active) {
            input.forceActiveFocus()
        } else if (visible) {
            App.closeRun()
        }
    }

    Item {
        id: root
        anchors.fill: parent

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeLgInc
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: 16
                anchors.rightMargin: 16
                anchors.topMargin: 1
                height: 1
                color: Expressive.glassHairline
                opacity: 0.5
            }
        }

        Column {
            id: column
            x: 12
            y: 12
            width: parent.width - 24
            spacing: 8

            Rectangle {
                id: inputSlot
                width: column.width
                height: 48
                radius: Expressive.shapeFull
                color: Expressive.withAlpha(Expressive.content, 0.07)
                border.width: 1
                border.color: input.activeFocus ? App.accentColor : Expressive.withAlpha(Expressive.outlineVariant, 0.6)

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    visible: input.text.length === 0
                    text: "输入命令、路径或 URL"
                    color: Expressive.withAlpha(Expressive.contentVariant, 0.75)
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.body.size
                }

                TextInput {
                    id: input
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.leftMargin: 20
                    anchors.rightMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    height: parent.height
                    verticalAlignment: TextInput.AlignVCenter
                    color: Expressive.content
                    selectionColor: App.accentColor
                    selectedTextColor: App.onAccentColor
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.body.size
                    selectByMouse: true
                    clip: true
                    onTextEdited: App.setRunQuery(text)

                    Keys.onPressed: (event) => {
                        if (event.key === Qt.Key_Escape) {
                            App.closeRun()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Tab) {
                            App.runSelectedCandidate()
                            event.accepted = true
                        } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                            const admin = (event.modifiers & Qt.ControlModifier) !== 0
                                && (event.modifiers & Qt.ShiftModifier) !== 0
                            App.runRawInput(input.text, admin)
                            event.accepted = true
                        } else if (event.key === Qt.Key_Up) {
                            App.moveRunSelection(-1)
                            event.accepted = true
                        } else if (event.key === Qt.Key_Down) {
                            App.moveRunSelection(1)
                            event.accepted = true
                        }
                    }
                }
            }

            Column {
                id: candidateColumn
                width: column.width
                visible: App.runCandidates.length > 0
                spacing: 2

                Repeater {
                    model: App.runCandidates
                    delegate: Rectangle {
                        id: row
                        width: candidateColumn.width
                        height: 44
                        radius: Expressive.shapeMd
                        color: index === App.runSelected
                            ? Expressive.withAlpha(App.accentColor, 0.18)
                            : (rowMouse.containsMouse
                               ? Expressive.withAlpha(Expressive.content, 0.08)
                               : "transparent")

                        Text {
                            id: nameLabel
                            anchors.left: parent.left
                            anchors.leftMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, parent.width * 0.55)
                            text: modelData.displayName || modelData.name
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: index === App.runSelected ? 600 : 400
                        }

                        Text {
                            anchors.left: nameLabel.right
                            anchors.leftMargin: 12
                            anchors.right: parent.right
                            anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.detail || ""
                            elide: Text.ElideMiddle
                            color: Expressive.withAlpha(Expressive.contentVariant, 0.8)
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }

                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: App.runCandidateAt(index)
                        }
                    }
                }
            }

            Text {
                width: column.width
                height: 20
                visible: App.runError.length > 0
                text: App.runError
                elide: Text.ElideRight
                color: Expressive.error
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Text {
                width: column.width
                height: 20
                text: "Enter 运行输入 · Tab 运行选中候选 · Ctrl+Shift+Enter 管理员 · Esc 关闭"
                elide: Text.ElideRight
                color: Expressive.withAlpha(Expressive.contentVariant, 0.8)
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.caption.size
            }
        }
    }
}
