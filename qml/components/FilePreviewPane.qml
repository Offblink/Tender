import QtQuick
import Tender

// Shared preview column for the Tender file picker and the Explorer preview
// sidebar. `mode` selects picker-specific icon/image layouts, generic file
// previews for openFile/saveFile, or `explorer` (text snippets + file glyphs).
Item {
    id: mp
    property var preview: ({})
    property string mode: "pickImage"

    readonly property bool isIcon: mode === "pickIcon"
    readonly property bool isExplorer: mode === "explorer"
    readonly property bool isGeneric: mode === "openFile" || mode === "saveFile"
    readonly property bool detailsMode: isExplorer || isGeneric
    readonly property bool ready: !!(preview && preview.ok === true)
    readonly property string url: preview && preview.url ? preview.url : ""
    readonly property string kind: preview && preview.kind
        ? preview.kind : (detailsMode ? "other" : "image")
    readonly property int frames: preview && preview.frames ? preview.frames : 1
    readonly property bool imageReady: ready && !isIcon
        && (mode === "pickImage" || kind === "image")
    readonly property bool textReady: ready && kind === "text"
    readonly property bool glyphReady: ready && detailsMode && !imageReady && !textReady
    readonly property bool multi: !!(preview && preview.multi)

    Column {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: 12

        Text {
            text: mp.isIcon ? "图标预览" : (mp.detailsMode ? "预览" : "图片预览")
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.labelLarge.size
            font.weight: Expressive.type.labelLarge.weight
        }

        Rectangle {
            width: parent.width
            height: mp.isIcon ? 96 : 180
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLow
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            clip: true

            // Large image / first frame.
            Image {
                visible: mp.imageReady && mp.frames <= 1
                anchors.centerIn: parent
                width: Math.min(parent.width - 16, 200)
                height: Math.min(parent.height - 16, 164)
                source: mp.imageReady && mp.frames <= 1 ? mp.url : ""
                sourceSize.width: 400
                sourceSize.height: 400
                fillMode: Image.PreserveAspectFit
                smooth: true
            }

            // Animated images (wallpaper GIFs, explorer GIFs).
            AnimatedImage {
                visible: mp.imageReady && mp.frames > 1
                anchors.centerIn: parent
                width: Math.min(parent.width - 16, 200)
                height: Math.min(parent.height - 16, 164)
                source: mp.imageReady && mp.frames > 1 ? mp.url : ""
                fillMode: Image.PreserveAspectFit
                smooth: true
                playing: mp.imageReady && mp.frames > 1
            }

            // Multi-size icon previews (64 / 48 / 32) for the icon picker.
            Row {
                visible: mp.isIcon && mp.ready
                anchors.centerIn: parent
                spacing: 14
                Column {
                    spacing: 4
                    Image {
                        width: 64
                        height: 64
                        source: mp.url
                        sourceSize.width: 64
                        sourceSize.height: 64
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        anchors.horizontalCenter: parent.horizontalCenter
                    }
                    Text {
                        text: "64"
                        anchors.horizontalCenter: parent.horizontalCenter
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
                Column {
                    spacing: 4
                    Image {
                        width: 48
                        height: 48
                        source: mp.url
                        sourceSize.width: 48
                        sourceSize.height: 48
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        anchors.horizontalCenter: parent.horizontalCenter
                    }
                    Text {
                        text: "48"
                        anchors.horizontalCenter: parent.horizontalCenter
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
                Column {
                    spacing: 4
                    Image {
                        width: 32
                        height: 32
                        source: mp.url
                        sourceSize.width: 32
                        sourceSize.height: 32
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        anchors.horizontalCenter: parent.horizontalCenter
                    }
                    Text {
                        text: "32"
                        anchors.horizontalCenter: parent.horizontalCenter
                        color: Expressive.contentVariant
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
            }

            // Bounded plain-text snippet for the Explorer.
            Rectangle {
                visible: mp.textReady
                anchors.fill: parent
                anchors.margins: 10
                radius: Expressive.shapeMd
                color: Expressive.surfaceContainerLowest
                clip: true

                Text {
                    anchors.fill: parent
                    anchors.margins: 8
                    text: mp.textReady && mp.preview.text ? mp.preview.text : ""
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                    wrapMode: Text.Wrap
                    elide: Text.ElideRight
                    maximumLineCount: 14
                    clip: true
                }
            }

            // Metadata-only previews (folders, executables, archives, ...).
            Column {
                visible: mp.glyphReady
                anchors.centerIn: parent
                spacing: 8

                FileGlyph {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 56
                    height: 56
                    kind: mp.preview && mp.preview.iconKind
                        ? mp.preview.iconKind : "file"
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: !!(mp.preview && mp.preview.typeName)
                    text: mp.preview && mp.preview.typeName ? mp.preview.typeName : ""
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }

            Text {
                visible: !mp.ready
                anchors.centerIn: parent
                width: parent.width - 24
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: mp.multi
                    ? "已选择 " + mp.preview.count + " 项\n选择单个项目以预览"
                    : (mp.preview && mp.preview.error
                        ? mp.preview.error : "选择一个项目以预览")
                color: Expressive.contentVariant
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }
        }

        Text {
            visible: !mp.multi && !!(mp.preview && mp.preview.name)
            width: parent.width
            text: mp.preview && mp.preview.name ? mp.preview.name : ""
            elide: Text.ElideMiddle
            color: Expressive.content
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            font.weight: 500
        }

        Text {
            visible: !mp.multi && !!(mp.preview && mp.preview.name)
            width: parent.width
            wrapMode: Text.Wrap
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
            text: {
                if (!mp.preview)
                    return ""
                var parts = []
                if (mp.detailsMode && mp.preview.typeName && mp.kind !== "image")
                    parts.push(mp.preview.typeName)
                if (mp.preview.width > 0)
                    parts.push(mp.preview.width + " × " + mp.preview.height)
                if (mp.preview.format)
                    parts.push(mp.preview.format)
                if (!mp.isIcon && mp.frames > 1)
                    parts.push(mp.frames + " 帧")
                if (mp.preview.sizeText)
                    parts.push(mp.preview.sizeText)
                if (mp.detailsMode && mp.preview.modifiedText)
                    parts.push(mp.preview.modifiedText)
                return parts.join(" · ")
            }
        }

        Text {
            visible: mp.detailsMode && !mp.multi && !!(mp.preview && mp.preview.path)
            width: parent.width
            text: mp.preview && mp.preview.path ? mp.preview.path : ""
            elide: Text.ElideMiddle
            color: Expressive.contentVariant
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }
    }
}
