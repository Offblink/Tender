import QtQuick
import QtQuick.Window
import ElevenToEight

Window {
    id: win
    objectName: "charmsWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden

    readonly property int widthLogical: 86

    Item {
        id: focusScope
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: App.dismissCharms()
    }

    Item {
        id: slideRoot
        anchors.fill: parent
        x: win.visible ? 0 : width
        Behavior on x {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motion.fast
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Expressive.curveMain
            }
        }

        Rectangle {
            anchors.fill: parent
            radius: Expressive.shapeXl
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder

            Column {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: 86

            Repeater {
                model: [
                    { label: "搜索", glyph: "\uE721", action: "search" },
                    { label: "共享", glyph: "\uE72D", action: "share" },
                    { label: "开始", glyph: "\uE80F", action: "start" },
                    { label: "设备", glyph: "\uE772", action: "device" },
                    { label: "设置", glyph: "\uE713", action: "settings" }
                ]
                delegate: Item {
                    width: 86
                    height: 66

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: Expressive.shapeLg
                        color: mouse.containsMouse
                            ? Expressive.withAlpha(Expressive.content, 0.10)
                            : "transparent"
                        Behavior on color {
                            ColorAnimation {
                                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                            }
                        }
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 4
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: modelData.glyph
                            color: Expressive.content
                            font.family: "Segoe MDL2 Assets"
                            font.pixelSize: 20
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: modelData.label
                            color: Expressive.contentVariant
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                            font.weight: Expressive.type.labelMedium.weight
                        }
                    }

                    MouseArea {
                        id: mouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: App.charmsAction(modelData.action)
                    }
                }
            }
        }
        }
    }

    onActiveChanged: {
        if (active)
            focusScope.forceActiveFocus()
    }

    onVisibleChanged: {
        if (visible)
            focusScope.forceActiveFocus()
    }
}
