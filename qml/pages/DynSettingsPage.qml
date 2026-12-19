import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    property string selectedPath: Wallpaper.gifPath
    property string selectedCrop: Wallpaper.crop
    property var gifInfo: ({})
    property string localError: ""
    property real selX: 0
    property real selY: 0
    property real selW: 1
    property real selH: 1

    function fileUrl(p) {
        return "file:///" + encodeURI(String(p).replace(/\\/g, "/"))
    }

    function parseCrop() {
        var parts = String(selectedCrop).split(",")
        if (parts.length === 4) {
            var x = parseFloat(parts[0]), y = parseFloat(parts[1])
            var w = parseFloat(parts[2]), h = parseFloat(parts[3])
            if (!isNaN(x) && !isNaN(y) && !isNaN(w) && !isNaN(h) && w > 0 && h > 0) {
                selX = Math.max(0, Math.min(1, x))
                selY = Math.max(0, Math.min(1, y))
                selW = Math.max(0.001, Math.min(1 - selX, w))
                selH = Math.max(0.001, Math.min(1 - selY, h))
                return
            }
        }
        selX = 0; selY = 0; selW = 1; selH = 1
    }

    function reloadInfo() {
        localError = ""
        parseCrop()
        if (selectedPath.length === 0) {
            gifInfo = ({});
            return
        }
        var info = Wallpaper.inspectGif(selectedPath)
        gifInfo = info
        if (!info.ok)
            localError = info.error
    }

    function applyCropSelection() {
        selectedCrop = selX.toFixed(4) + "," + selY.toFixed(4) + ","
            + selW.toFixed(4) + "," + selH.toFixed(4)
    }

    function fitSelectionToScreenAspect() {
        var imgW = previewArea.imgW
        var imgH = previewArea.imgH
        if (imgW <= 0 || imgH <= 0)
            return
        var target = Wallpaper.screenAspect > 0
            ? Wallpaper.screenAspect : page.width / Math.max(1, page.height)
        if (!(target > 0))
            return
        var sw = selW * imgW
        var sh = selH * imgH
        if (sw <= 0 || sh <= 0)
            return
        var cx = selX * imgW + sw / 2
        var cy = selY * imgH + sh / 2
        var wantW = sw
        var wantH = sh
        if (sw / sh < target) {
            wantW = sh * target
            if (wantW > imgW) {
                wantW = imgW
                wantH = wantW / target
            }
        } else {
            wantH = sw / target
            if (wantH > imgH) {
                wantH = imgH
                wantW = wantH * target
            }
        }
        wantW = Math.max(1, Math.min(imgW, wantW))
        wantH = Math.max(1, Math.min(imgH, wantH))
        var nx = Math.max(0, Math.min(imgW - wantW, cx - wantW / 2))
        var ny = Math.max(0, Math.min(imgH - wantH, cy - wantH / 2))
        selX = nx / imgW
        selY = ny / imgH
        selW = wantW / imgW
        selH = wantH / imgH
        applyCropSelection()
    }

    Component.onCompleted: {
        var preset = Wallpaper.takePresetPath()
        if (preset && preset.length > 0) {
            selectedPath = preset
            selectedCrop = ""
        }
        reloadInfo()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: Math.max(flick.height, col.height + 48)
        clip: true

        Column {
            id: col
            x: 48
            y: 32
            width: flick.width - 96
            spacing: 16

            PageHeader {
                width: parent.width
                title: "壁纸"
                subtitle: "允许动态壁纸（GIF 动图）与静态图片，图标照常显示和点击"
                showBack: true
                onBackClicked: App.pageBack()
            }

            Rectangle {
                width: parent.width
                height: previewCol.implicitHeight + 40
                radius: Expressive.shapeXl
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: previewCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 12

                    Row {
                        width: parent.width
                        spacing: 10
                        Text {
                            text: "预览与选区"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }
                        Item { width: parent.width - 300; height: 1 }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: Wallpaper.active ? Wallpaper.statusText : "未启用"
                            color: Wallpaper.active ? App.accentColor : Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    Item {
                        id: previewArea
                        width: parent.width
                        height: Math.max(360, flick.height - 384)

                        Rectangle {
                            anchors.fill: parent
                            radius: Expressive.shapeLg
                            color: Expressive.surfaceContainerLowest
                            border.width: 1
                            border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.4)

                            Text {
                                anchors.centerIn: parent
                                visible: page.selectedPath.length === 0
                                text: "选择一张 GIF 动图或静态图片开始"
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.body.size
                            }
                        }

                        readonly property real imgW: gifInfo.width > 0 ? gifInfo.width : 1
                        readonly property real imgH: gifInfo.height > 0 ? gifInfo.height : 1
                        readonly property real scaleFactor: Math.min(
                            (width - 24) / imgW, (height - 24) / imgH)
                        readonly property real dispW: imgW * scaleFactor
                        readonly property real dispH: imgH * scaleFactor
                        readonly property real dispX: (width - dispW) / 2
                        readonly property real dispY: (height - dispH) / 2

                        Image {
                            visible: page.selectedPath.length > 0 && gifInfo.ok === true
                                && !(gifInfo.frames > 1)
                            x: previewArea.dispX
                            y: previewArea.dispY
                            width: previewArea.dispW
                            height: previewArea.dispH
                            source: page.selectedPath.length > 0 ? page.fileUrl(page.selectedPath) : ""
                            fillMode: Image.Stretch
                            cache: false
                        }

                        AnimatedImage {
                            visible: page.selectedPath.length > 0 && gifInfo.ok === true
                                && gifInfo.frames > 1
                            x: previewArea.dispX
                            y: previewArea.dispY
                            width: previewArea.dispW
                            height: previewArea.dispH
                            source: page.selectedPath.length > 0 ? page.fileUrl(page.selectedPath) : ""
                            fillMode: Image.Stretch
                            playing: true
                            cache: false
                        }

                        Item {
                            id: cropLayer
                            visible: page.selectedPath.length > 0 && gifInfo.ok === true
                            x: previewArea.dispX
                            y: previewArea.dispY
                            width: previewArea.dispW
                            height: previewArea.dispH

                            // Dim outside the crop selection.
                            Rectangle {
                                x: 0; y: 0
                                width: parent.width; height: page.selY * parent.height
                                color: Expressive.withAlpha("#000000", 0.45)
                            }
                            Rectangle {
                                x: 0; y: (page.selY + page.selH) * parent.height
                                width: parent.width
                                height: parent.height - y
                                color: Expressive.withAlpha("#000000", 0.45)
                            }
                            Rectangle {
                                x: 0; y: page.selY * parent.height
                                width: page.selX * parent.width
                                height: page.selH * parent.height
                                color: Expressive.withAlpha("#000000", 0.45)
                            }
                            Rectangle {
                                x: (page.selX + page.selW) * parent.width
                                y: page.selY * parent.height
                                width: parent.width - x
                                height: page.selH * parent.height
                                color: Expressive.withAlpha("#000000", 0.45)
                            }

                            Rectangle {
                                x: page.selX * parent.width
                                y: page.selY * parent.height
                                width: page.selW * parent.width
                                height: page.selH * parent.height
                                color: "transparent"
                                border.width: 2
                                border.color: App.accentColor
                                radius: 2
                            }

                            MouseArea {
                                anchors.fill: parent
                                preventStealing: true
                                acceptedButtons: Qt.LeftButton
                                property real startX: 0
                                property real startY: 0
                                property bool dragging: false
                                property bool moving: false
                                property real moveOffsetX: 0
                                property real moveOffsetY: 0
                                cursorShape: moving ? Qt.ClosedHandCursor : Qt.CrossCursor
                                onPressed: (mouse) => {
                                    var mx = Math.max(0, Math.min(1, mouse.x / width))
                                    var my = Math.max(0, Math.min(1, mouse.y / height))
                                    if (page.selectedCrop.length > 0
                                        && mx >= page.selX && mx <= page.selX + page.selW
                                        && my >= page.selY && my <= page.selY + page.selH) {
                                        moving = true
                                        dragging = false
                                        moveOffsetX = mx - page.selX
                                        moveOffsetY = my - page.selY
                                        return
                                    }
                                    moving = false
                                    startX = mx
                                    startY = my
                                    dragging = true
                                    page.selX = startX
                                    page.selY = startY
                                    page.selW = 0.001
                                    page.selH = 0.001
                                }
                                onPositionChanged: (mouse) => {
                                    if (!pressed)
                                        return
                                    var cx = Math.max(0, Math.min(1, mouse.x / width))
                                    var cy = Math.max(0, Math.min(1, mouse.y / height))
                                    if (moving) {
                                        page.selX = Math.max(0,
                                            Math.min(1 - page.selW, cx - moveOffsetX))
                                        page.selY = Math.max(0,
                                            Math.min(1 - page.selH, cy - moveOffsetY))
                                        return
                                    }
                                    if (!dragging)
                                        return
                                    page.selX = Math.min(startX, cx)
                                    page.selY = Math.min(startY, cy)
                                    page.selW = Math.max(0.001, Math.abs(cx - startX))
                                    page.selH = Math.max(0.001, Math.abs(cy - startY))
                                }
                                onReleased: {
                                    if (moving) {
                                        moving = false
                                        page.applyCropSelection()
                                        return
                                    }
                                    dragging = false
                                    if (page.selW * width < 6 || page.selH * height < 6) {
                                        page.selX = 0; page.selY = 0; page.selW = 1; page.selH = 1
                                        page.selectedCrop = ""
                                    } else {
                                        page.fitSelectionToScreenAspect()
                                    }
                                }
                                onCanceled: {
                                    dragging = false
                                    moving = false
                                }
                            }
                        }
                    }

                    Row {
                        spacing: 10
                        Text {
                            visible: page.selectedPath.length > 0 && gifInfo.ok === true
                            anchors.verticalCenter: parent.verticalCenter
                            text: gifInfo.width + " × " + gifInfo.height
                                + (gifInfo.frames > 1 ? " · " + gifInfo.frames + " 帧" : " · 静态图片")
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            visible: page.selectedPath.length > 0 && gifInfo.ok === true
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.selectedCrop.length > 0
                                ? "选区：" + Math.round(page.selW * 100) + "% × "
                                  + Math.round(page.selH * 100) + "%"
                                : "整图居中铺满屏幕"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    Row {
                        spacing: 8
                        Button {
                            text: "选择图片…"
                            buttonRole: 2
                            onClicked: Wallpaper.pickGif()
                        }
                        Button {
                            text: "清除选区（铺满）"
                            buttonRole: 3
                            visible: page.selectedCrop.length > 0
                            onClicked: {
                                page.selectedCrop = ""
                                page.parseCrop()
                            }
                        }
                        Button {
                            text: "应用壁纸"
                            buttonRole: 1
                            enabled: page.selectedPath.length > 0 && gifInfo.ok === true
                            onClicked: {
                                page.localError = ""
                                if (!Wallpaper.apply(page.selectedPath, page.selectedCrop)) {
                                    page.localError = Wallpaper.error
                                } else {
                                    // Dyn renders its own copy; point the preview there so
                                    // the original image is not kept open by the page.
                                    page.selectedPath = Wallpaper.gifPath
                                    page.selectedCrop = Wallpaper.crop
                                    page.reloadInfo()
                                }
                            }
                        }
                        Button {
                            text: "停止"
                            buttonRole: 2
                            visible: Wallpaper.active
                            onClicked: Wallpaper.stop()
                        }
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: page.selectedPath.length > 0
                        text: page.selectedPath
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        visible: page.localError.length > 0 || Wallpaper.error.length > 0
                        text: page.localError.length > 0 ? page.localError : Wallpaper.error
                        color: Expressive.error
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: "在预览图上拖出矩形，就只把这块铺满桌面；松手后按屏幕比例自动成形。取消选区则整图居中铺满，不变形。"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }
            }
        }
    }

    Connections {
        target: App
        function onPickerResult(requester, accepted, path) {
            if (requester !== "wallpaper.gif")
                return
            if (!accepted || path.length === 0)
                return
            page.selectedPath = path
            page.selectedCrop = ""
            page.reloadInfo()
        }
    }

    ScrollBar {
        target: flick
        anchors.top: flick.top
        anchors.bottom: flick.bottom
        anchors.topMargin: 32
        anchors.bottomMargin: 32
        anchors.right: parent.right
        anchors.rightMargin: 24
    }
}
