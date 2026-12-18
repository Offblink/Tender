import QtQuick
import Tender

// Tender-styled icon picker for the file window context menu. Only offers
// built-in self-drawn FileGlyph kinds (never Windows/Shell icons).
Item {
    id: root
    property bool open: false
    property string fileName: ""
    property string currentKind: ""

    readonly property var choices: [
        { kind: "", label: "默认", glyph: "file" },
        { kind: "folder", label: "文件夹", glyph: "folder" },
        { kind: "file", label: "文件", glyph: "file" },
        { kind: "doc", label: "文档", glyph: "doc" },
        { kind: "text", label: "文本", glyph: "text" },
        { kind: "image", label: "图片", glyph: "image" },
        { kind: "video", label: "视频", glyph: "video" },
        { kind: "audio", label: "音频", glyph: "audio" },
        { kind: "archive", label: "压缩包", glyph: "archive" },
        { kind: "code", label: "代码", glyph: "code" },
        { kind: "pdf", label: "PDF", glyph: "pdf" },
        { kind: "exe", label: "程序", glyph: "exe" },
        { kind: "lnk", label: "快捷方式", glyph: "lnk" }
    ]

    signal picked(string kind)
    signal defaultRequested()
    signal cancelled()

    visible: open
    z: 1000

    function show(name, current) {
        fileName = name
        currentKind = current
        open = true
    }

    function close() {
        open = false
    }

    Rectangle {
        anchors.fill: parent
        color: Expressive.withAlpha(Expressive.contentLight, 0.45)
        MouseArea {
            anchors.fill: parent
            onClicked: {
                root.open = false
                root.cancelled()
            }
        }
    }

    Rectangle {
        id: card
        width: 552
        height: content.implicitHeight + 48
        anchors.centerIn: parent
        radius: Expressive.shapeXl
        color: Expressive.surfaceContainerHighLight
        y: parent ? (parent.height - height) / 2 + (root.open ? 0 : 12) : 0

        Behavior on y {
            NumberAnimation {
                duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastSpatial
                easing.type: Easing.OutBack
                easing.overshoot: Expressive.springOvershoot
            }
        }

        Column {
            id: content
            x: 24
            y: 24
            width: card.width - 48
            spacing: 14

            Text {
                width: parent.width
                text: "更改图标"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.subtitle.size
                font.weight: Expressive.type.subtitle.weight
            }

            Text {
                width: parent.width
                text: root.fileName
                elide: Text.ElideMiddle
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Grid {
                id: grid
                width: parent.width
                columns: 6
                spacing: 8

                Repeater {
                    model: root.choices
                    delegate: Item {
                        id: tile
                        property var choice: modelData
                        readonly property bool selected: root.currentKind === choice.kind
                        readonly property bool hovered: tileHover.hovered
                        width: (grid.width - grid.spacing * (grid.columns - 1)) / grid.columns
                        height: 84

                        HoverHandler {
                            id: tileHover
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: Expressive.shapeLg
                            color: tile.hovered
                                ? Expressive.surfaceContainerHigh
                                : Expressive.surfaceContainerLow
                            border.width: tile.selected ? 2 : 0
                            border.color: App.accentColor

                            Behavior on color {
                                ColorAnimation {
                                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                }
                            }

                            FileGlyph {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 10
                                width: 36
                                height: 36
                                kind: tile.choice.glyph
                            }

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                anchors.bottom: parent.bottom
                                anchors.bottomMargin: 8
                                text: tile.choice.label
                                color: tile.selected ? App.accentColor : Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                                font.weight: tile.selected ? 600 : 400
                            }

                            MouseArea {
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    root.open = false
                                    if (tile.choice.kind === "")
                                        root.defaultRequested()
                                    else
                                        root.picked(tile.choice.kind)
                                }
                            }
                        }
                    }
                }
            }

            Row {
                anchors.right: parent.right
                spacing: 8

                Button {
                    text: "恢复默认"
                    buttonRole: 3
                    onClicked: {
                        root.open = false
                        root.defaultRequested()
                    }
                }

                Button {
                    text: "取消"
                    buttonRole: 2
                    onClicked: {
                        root.open = false
                        root.cancelled()
                    }
                }
            }
        }
    }
}
