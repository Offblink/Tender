import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "runWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 560
    height: 72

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

    Connections {
        target: App
        function onRunStateChanged() {
            if (!win.visible)
                return
            if (input.text !== App.runQuery) {
                input.text = App.runQuery
                input.cursorPosition = input.text.length
            }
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

        Rectangle {
            id: inputSlot
            x: 12
            y: 12
            width: parent.width - 24
            height: 48
            radius: Expressive.shapeFull
            color: Expressive.withAlpha(Expressive.content, runInputHover.hovered ? 0.11 : 0.07)
            border.width: 1
            border.color: input.activeFocus
                ? App.accentColor
                : (runInputHover.hovered
                   ? Expressive.withAlpha(App.accentColor, 0.6)
                   : Expressive.withAlpha(Expressive.outlineVariant, 0.6))

            HoverHandler {
                id: runInputHover
                cursorShape: Qt.IBeamCursor
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                cursorShape: Qt.IBeamCursor
                onClicked: input.forceActiveFocus()
            }

            Behavior on color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }
            Behavior on border.color {
                ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
            }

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

            Text {
                id: ghost
                x: input.x + input.contentWidth + 2
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(0, inputSlot.width - x - 20)
                visible: App.runHintText.length > 0 && App.runHintMode.length > 0 && input.text.length > 0
                text: App.runHintMode === "suffix"
                    ? App.runHintText
                    : ("\u27A1 " + App.runHintText)
                elide: Text.ElideRight
                clip: true
                color: Expressive.withAlpha(Expressive.contentVariant, 0.78)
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
                        App.browseRunHistory(-1)
                        event.accepted = true
                    } else if (event.key === Qt.Key_Down) {
                        App.browseRunHistory(1)
                        event.accepted = true
                    }
                }
            }
        }

        Text {
            x: 20
            y: 68
            width: parent.width - 40
            height: 20
            visible: App.runError.length > 0
            text: App.runError
            elide: Text.ElideRight
            color: Expressive.error
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
        }
    }
}
