import QtQuick
import QtQuick.Window
import Tender

Window {
    id: win
    objectName: "avatarCropWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    color: "transparent"
    visibility: Window.Hidden
    width: 520
    height: 584

    property string imagePath: ""
    property string imageUrl: ""
    property int cropNonce: 0
    property bool imgReady: false
    property bool loadFailed: false
    property bool saving: false
    property string errorText: ""
    // Crop circle in preview display pixels, relative to the displayed image.
    property real cx: 0
    property real cy: 0
    property real radius: 0
    property real dispW: 0
    property real dispH: 0

    readonly property real maxFitW: 440
    readonly property real maxFitH: 388
    readonly property real minRadius: Math.max(2, Math.min(20, Math.min(dispW, dispH) * 0.25))

    function resetCrop() {
        if (photo.implicitWidth <= 0 || photo.implicitHeight <= 0)
            return
        var s = Math.min(maxFitW / photo.implicitWidth, maxFitH / photo.implicitHeight)
        dispW = photo.implicitWidth * s
        dispH = photo.implicitHeight * s
        radius = Math.min(dispW, dispH) / 3
        cx = dispW / 2
        cy = dispH / 2
        clampRadius()
        clampPosition()
        imgReady = true
        loadFailed = false
        errorText = ""
    }

    function clampPosition() {
        cx = Math.max(radius, Math.min(dispW - radius, cx))
        cy = Math.max(radius, Math.min(dispH - radius, cy))
    }

    function clampRadius() {
        var maxR = Math.min(cx, cy, dispW - cx, dispH - cy)
        radius = Math.max(minRadius, Math.min(maxR, radius))
    }

    function hitMode(x, y) {
        var dx = x - cx
        var dy = y - cy
        var dist = Math.sqrt(dx * dx + dy * dy)
        if (dist <= radius)
            return "move"
        if (Math.abs(dist - radius) <= 12)
            return "resize"
        return ""
    }

    function confirmCrop() {
        if (!imgReady || saving || dispW <= 0 || dispH <= 0)
            return
        errorText = ""
        saving = true
        var ok = App.applyAvatarCrop(cx / dispW, cy / dispH, radius / dispW)
        saving = false
        if (!ok)
            errorText = "无法保存头像，请换一张图片重试。"
    }

    function cancelCrop() {
        if (saving)
            return
        App.closeAvatarCrop()
    }

    onVisibleChanged: {
        if (visible) {
            root.forceActiveFocus()
        } else {
            imgReady = false
            loadFailed = false
            saving = false
            errorText = ""
            cropMouse.dragging = false
            cropMouse.dragMode = ""
        }
    }

    onCropNonceChanged: {
        if (visible && photo.status === Image.Ready)
            resetCrop()
    }

    onCxChanged: maskCanvas.requestPaint()
    onCyChanged: maskCanvas.requestPaint()
    onRadiusChanged: maskCanvas.requestPaint()
    onDispWChanged: maskCanvas.requestPaint()
    onDispHChanged: maskCanvas.requestPaint()

    onClosing: (close) => {
        close.accepted = false
        cancelCrop()
    }

    Item {
        id: root
        anchors.fill: parent
        focus: true

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Escape) {
                win.cancelCrop()
                event.accepted = true
                return
            }
            if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && win.imgReady) {
                win.confirmCrop()
                event.accepted = true
            }
        }

        PopupSurface {
            anchors.fill: parent
            hairline: false
            color: Expressive.surface
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
        }

        Item {
            id: header
            x: 24
            y: 20
            width: parent.width - 48
            height: 54

            TenderText {
                role: "titleMedium"
                id: titleText
                width: parent.width
                text: "裁剪头像"
                color: Expressive.content
            }

            TenderText {
                role: "caption"
                anchors.top: titleText.bottom
                anchors.topMargin: 4
                width: parent.width
                text: "拖动圆形区域调整位置，滚轮或拖住圆边缩放"
                elide: Text.ElideRight
                color: Expressive.contentVariant
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                onPressed: (mouse) => {
                    if (mouse.button === Qt.LeftButton)
                        win.startSystemMove()
                }
            }
        }

        Rectangle {
            id: previewCard
            x: 24
            y: header.y + header.height + 12
            width: parent.width - 48
            height: 420
            radius: Expressive.shapeLg
            color: Expressive.surfaceContainerLow
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
            clip: true

            Item {
                id: imageStage
                anchors.centerIn: parent
                width: win.dispW
                height: win.dispH
                visible: win.imgReady

                Image {
                    id: photo
                    anchors.fill: parent
                    source: win.visible ? win.imageUrl : ""
                    fillMode: Image.PreserveAspectFit
                    asynchronous: false
                    cache: false
                    smooth: true
                    onStatusChanged: {
                        if (status === Image.Ready) {
                            win.resetCrop()
                        } else if (status === Image.Error) {
                            win.imgReady = false
                            win.loadFailed = true
                        } else if (status === Image.Loading) {
                            win.imgReady = false
                            win.loadFailed = false
                        }
                    }
                }

                Canvas {
                    id: maskCanvas
                    anchors.fill: parent
                    onWidthChanged: requestPaint()
                    onHeightChanged: requestPaint()
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.clearRect(0, 0, width, height)
                        if (win.radius <= 0)
                            return
                        ctx.beginPath()
                        ctx.rect(0, 0, width, height)
                        ctx.moveTo(win.cx + win.radius, win.cy)
                        ctx.arc(win.cx, win.cy, win.radius, 0, Math.PI * 2, false)
                        ctx.closePath()
                        ctx.fillStyle = "rgba(0, 0, 0, 0.56)"
                        ctx.fill("evenodd")
                    }
                }

                Rectangle {
                    id: cropRing
                    x: win.cx - win.radius
                    y: win.cy - win.radius
                    width: win.radius * 2
                    height: win.radius * 2
                    radius: win.radius
                    color: "transparent"
                    border.width: 2
                    border.color: Expressive.primary
                }

                MouseArea {
                    id: cropMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton
                    preventStealing: true
                    property bool dragging: false
                    property string dragMode: ""
                    property string hoverMode: ""
                    cursorShape: dragging
                                 ? Qt.ClosedHandCursor
                                 : (hoverMode === "resize"
                                    ? Qt.SizeHorCursor
                                    : (hoverMode === "move" ? Qt.OpenHandCursor : Qt.ArrowCursor))

                    function refreshHover(x, y) {
                        hoverMode = win.hitMode(x, y)
                    }

                    onEntered: refreshHover(mouseX, mouseY)
                    onExited: hoverMode = ""
                    onPressed: (mouse) => {
                        if (!win.imgReady)
                            return
                        var mode = win.hitMode(mouse.x, mouse.y)
                        dragMode = mode
                        dragging = mode.length > 0
                        mouse.accepted = true
                    }
                    onPositionChanged: (mouse) => {
                        if (!dragging) {
                            refreshHover(mouse.x, mouse.y)
                            return
                        }
                        if (dragMode === "move") {
                            win.cx = mouse.x
                            win.cy = mouse.y
                            win.clampPosition()
                        } else if (dragMode === "resize") {
                            var dx = mouse.x - win.cx
                            var dy = mouse.y - win.cy
                            win.radius = Math.max(win.minRadius, Math.sqrt(dx * dx + dy * dy))
                            win.clampRadius()
                            win.clampPosition()
                        }
                    }
                    onReleased: {
                        dragging = false
                        dragMode = ""
                    }
                    onCanceled: {
                        dragging = false
                        dragMode = ""
                    }
                    onWheel: (wheel) => {
                        if (!win.imgReady)
                            return
                        var step = wheel.angleDelta.y > 0 ? 8 : -8
                        win.radius = Math.max(win.minRadius, win.radius + step)
                        win.clampRadius()
                        win.clampPosition()
                        wheel.accepted = true
                    }
                }
            }

            TenderText {
                anchors.centerIn: parent
                visible: !win.imgReady && !win.loadFailed
                role: "bodyMedium"
                text: "正在加载图片…"
                color: Expressive.contentVariant
            }

            TenderText {
                anchors.centerIn: parent
                visible: win.loadFailed
                role: "bodyMedium"
                text: "无法读取这张图片"
                color: Expressive.error
            }
        }

        TenderText {
            id: errorLabel
            x: 24
            anchors.verticalCenter: actionRow.verticalCenter
            width: parent.width - actionRow.width - 24 - 12
            visible: win.errorText.length > 0
            role: "caption"
            elide: Text.ElideRight
            text: win.errorText
            color: Expressive.error
        }

        Row {
            id: actionRow
            anchors.right: parent.right
            anchors.rightMargin: 24
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 20
            spacing: 8

            Button {
                objectName: "avatarCropCancel"
                text: "取消"
                buttonRole: 3
                enabled: !win.saving
                onClicked: win.cancelCrop()
            }

            Button {
                objectName: "avatarCropConfirm"
                text: "确定"
                buttonRole: 1
                enabled: win.imgReady && !win.saving
                onClicked: win.confirmCrop()
            }
        }
    }
}
