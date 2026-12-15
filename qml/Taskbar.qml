import QtQuick
import QtQuick.Window
import Wag

Window {
    id: win
    objectName: "taskbarWindow"
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    visibility: Window.Hidden

    property string clockText: Qt.formatTime(new Date(), "HH:mm")
    property string dateText: Qt.formatDate(new Date(), "yyyy-MM-dd")

    Timer {
        interval: 1000
        repeat: true
        running: win.visible
        onTriggered: {
            var now = new Date()
            win.clockText = Qt.formatTime(now, "HH:mm")
            win.dateText = Qt.formatDate(now, "yyyy-MM-dd")
        }
    }

    function dropIndex(row, localX, draggedSlot) {
        var count = 0
        for (var i = 0; i < row.children.length; ++i) {
            var c = row.children[i]
            if (c === draggedSlot || c.delegateIndex === undefined)
                continue
            if (c.x + c.width / 2 < localX)
                count++
        }
        return count
    }

    Rectangle {
        anchors.fill: parent
        topLeftRadius: Expressive.shapeLg
        topRightRadius: Expressive.shapeLg
        bottomLeftRadius: 0
        bottomRightRadius: 0
        color: Expressive.glassRegularBg

        // Click on empty taskbar space dismisses open popups.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            onClicked: {
                App.closeFlyout()
                App.hideContextMenu()
            }
        }

        // Top hairline highlight (glass edge).
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 12
            anchors.rightMargin: 12
            height: 1
            color: Expressive.glassHairline
            opacity: 0.6
        }

        // Start button: four rounded squares, expressive hover pill.
        Item {
            id: startButton
            width: 44
            height: parent.height
            anchors.left: parent.left
            anchors.top: parent.top

            Rectangle {
                anchors.centerIn: parent
                width: 36
                height: 36
                radius: Expressive.shapeFull
                color: startMouse.containsMouse
                    ? Expressive.withAlpha(Expressive.content, 0.10)
                    : "transparent"

                Behavior on color {
                    ColorAnimation {
                        duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                    }
                }
            }

            Grid {
                anchors.centerIn: parent
                columns: 2
                spacing: 2
                Rectangle { width: 7; height: 7; radius: 2; color: Expressive.content }
                Rectangle { width: 7; height: 7; radius: 2; color: Expressive.content }
                Rectangle { width: 7; height: 7; radius: 2; color: Expressive.content }
                Rectangle { width: 7; height: 7; radius: 2; color: Expressive.content }
            }

            MouseArea {
                id: startMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onClicked: (event) => {
                    if (event.button === Qt.RightButton) {
                        var gp = mapToGlobal(event.x, event.y)
                        App.showContextMenu("start", "", Math.round(gp.x), Math.round(gp.y))
                    } else {
                        App.toggleStart()
                    }
                }
            }
        }

        // Pinned apps (drag to reorder; siblings slide aside magnet-style).
        Row {
            id: pinnedRow
            anchors.left: startButton.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            spacing: 2
            property int dragIndex: -1
            property int targetIndex: -1
            property real pointerX: 0
            property real dragOffset: 0
            property real pressX: 0
            readonly property real pitch: 42

            Repeater {
                model: App.pinnedApps
                delegate: Item {
                    id: pinSlot
                    property int delegateIndex: index
                    property bool isDragging: pinnedRow.dragIndex === index
                    readonly property real shift: {
                        var D = pinnedRow.dragIndex
                        var H = pinnedRow.targetIndex
                        if (D < 0 || index === D)
                            return 0
                        var w = pinnedRow.pitch
                        if (D < H && index > D && index <= H)
                            return -w
                        if (D > H && index >= H && index < D)
                            return w
                        return 0
                    }
                    width: 40
                    height: pinnedRow.height
                    z: isDragging ? 20 : 0

                    Item {
                        id: pinChip
                        width: pinSlot.width
                        height: pinSlot.height
                        x: pinSlot.isDragging
                            ? (pinnedRow.pointerX - pinnedRow.dragOffset - pinSlot.x)
                            : pinSlot.shift

                        Behavior on x {
                            enabled: !pinSlot.isDragging && pinnedRow.dragIndex >= 0
                            NumberAnimation {
                                duration: App.reducedMotion ? 1 : 180
                                easing.type: Easing.OutBack
                                easing.overshoot: 1.04
                            }
                        }

                        Rectangle {
                            anchors.centerIn: parent
                            width: 34
                            height: 34
                            radius: Expressive.shapeSm
                            color: pinMouse.containsMouse
                                ? Expressive.withAlpha(Expressive.content, 0.12)
                                : "transparent"

                            Behavior on color {
                                ColorAnimation {
                                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                }
                            }
                        }

                        Image {
                            anchors.centerIn: parent
                            width: 22
                            height: 22
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                            source: modelData.iconKey.length > 0 ? "image://icon/" + modelData.iconKey : ""
                        }

                        Text {
                            visible: modelData.iconKey.length === 0
                            anchors.centerIn: parent
                            text: modelData.name.substring(0, 1)
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                        }
                    }

                    MouseArea {
                        id: pinMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        property bool didDrag: false

                        onPressed: (ev) => {
                            var p = mapToItem(pinnedRow, ev.x, ev.y)
                            pinnedRow.dragIndex = index
                            pinnedRow.targetIndex = index
                            pinnedRow.pointerX = p.x
                            pinnedRow.pressX = p.x
                            pinnedRow.dragOffset = p.x - pinSlot.x
                            didDrag = false
                        }
                        onPositionChanged: (ev) => {
                            if (pinnedRow.dragIndex !== index)
                                return
                            var p = mapToItem(pinnedRow, ev.x, ev.y)
                            pinnedRow.pointerX = p.x
                            var center = p.x - pinnedRow.dragOffset + pinSlot.width / 2
                            var maxIdx = Math.max(0, App.pinnedApps.length - 1)
                            pinnedRow.targetIndex = Math.max(0, Math.min(maxIdx,
                                Math.round((center - 20) / pinnedRow.pitch)))
                            if (Math.abs(p.x - pinnedRow.pressX) > 4)
                                didDrag = true
                        }
                        onReleased: (ev) => {
                            if (pinnedRow.dragIndex === index) {
                                var from = index
                                var to = pinnedRow.targetIndex
                                var dragged = didDrag
                                pinnedRow.dragIndex = -1
                                pinnedRow.targetIndex = -1
                                didDrag = false
                                if (dragged) {
                                    if (from !== to)
                                        App.movePinnedApp(modelData.appId, to)
                                    return
                                }
                            }
                            if (ev.button === Qt.RightButton) {
                                var gp = mapToGlobal(ev.x, ev.y)
                                App.showContextMenu("pinned", modelData.appId, Math.round(gp.x), Math.round(gp.y))
                            } else {
                                App.launchApp(modelData.appId)
                            }
                        }
                        onCanceled: {
                            pinnedRow.dragIndex = -1
                            pinnedRow.targetIndex = -1
                            didDrag = false
                        }
                    }
                }
            }
        }

        Rectangle {
            id: pinDivider
            visible: App.pinnedApps.length > 0
            x: pinnedRow.x + pinnedRow.width + 4
            width: 1
            height: 20
            anchors.verticalCenter: parent.verticalCenter
            color: Expressive.withAlpha(Expressive.content, 0.15)
        }

        // Window buttons + tray.
        Row {
            id: windowButtons
            anchors.left: pinDivider.visible ? pinDivider.right : pinnedRow.right
            anchors.right: tray.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            clip: true
            property int dragIndex: -1
            property int targetIndex: -1
            property real pointerX: 0
            property real dragOffset: 0
            property real pressX: 0
            property real dragWidth: 0

            Repeater {
                model: App.windows
                delegate: Item {
                    id: winSlot
                    property int delegateIndex: index
                    property bool isDragging: windowButtons.dragIndex === index
                    readonly property real shift: {
                        var D = windowButtons.dragIndex
                        var H = windowButtons.targetIndex
                        if (D < 0 || index === D)
                            return 0
                        var w = windowButtons.dragWidth + 2
                        if (D < H && index > D && index <= H)
                            return -w
                        if (D > H && index >= H && index < D)
                            return w
                        return 0
                    }
                    width: Math.min(200, Math.max(96, titleText.implicitWidth + 48))
                    height: windowButtons.height
                    z: isDragging ? 20 : 0

                    Item {
                        id: winChip
                        width: winSlot.width
                        height: winSlot.height
                        x: winSlot.isDragging
                            ? (windowButtons.pointerX - windowButtons.dragOffset - winSlot.x)
                            : winSlot.shift

                        Behavior on x {
                            enabled: !winSlot.isDragging && windowButtons.dragIndex >= 0
                            NumberAnimation {
                                duration: App.reducedMotion ? 1 : 180
                                easing.type: Easing.OutBack
                                easing.overshoot: 1.04
                            }
                        }

                        Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: 1
                            anchors.rightMargin: 1
                            anchors.topMargin: 3
                            anchors.bottomMargin: 3
                            radius: Expressive.shapeSm
                            color: modelData.active
                                ? Expressive.withAlpha(Expressive.content, 0.12)
                                : (winMouse.containsMouse
                                   ? Expressive.withAlpha(Expressive.content, 0.07)
                                   : "transparent")

                            Behavior on color {
                                ColorAnimation {
                                    duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                                }
                            }
                        }

                        Rectangle {
                            visible: modelData.active
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            anchors.bottomMargin: 2
                            width: 24
                            height: 3
                            radius: Expressive.shapeFull
                            color: App.accentColor
                        }

                        Image {
                            id: iconImage
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            width: 16
                            height: 16
                            fillMode: Image.PreserveAspectFit
                            source: modelData.iconKey.length > 0 ? "image://icon/" + modelData.iconKey : ""
                        }

                        Text {
                            visible: modelData.iconKey.length === 0
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.title.substring(0, 1)
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                        }

                        Text {
                            id: titleText
                            anchors.left: iconImage.right
                            anchors.leftMargin: 8
                            anchors.right: parent.right
                            anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.title
                            elide: Text.ElideRight
                            color: Expressive.content
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelLarge.size
                            font.weight: Expressive.type.labelLarge.weight
                        }
                    }

                    MouseArea {
                        id: winMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton | Qt.RightButton
                        property bool didDrag: false

                        onPressed: (ev) => {
                            App.setTaskbarDrag(true)
                            var p = mapToItem(windowButtons, ev.x, ev.y)
                            windowButtons.dragIndex = index
                            windowButtons.targetIndex = index
                            windowButtons.pointerX = p.x
                            windowButtons.pressX = p.x
                            windowButtons.dragOffset = p.x - winSlot.x
                            windowButtons.dragWidth = winSlot.width
                            didDrag = false
                        }
                        onPositionChanged: (ev) => {
                            if (windowButtons.dragIndex !== index)
                                return
                            var p = mapToItem(windowButtons, ev.x, ev.y)
                            windowButtons.pointerX = p.x
                            var center = p.x - windowButtons.dragOffset + winSlot.width / 2
                            var count = 0
                            for (var i = 0; i < windowButtons.children.length; ++i) {
                                var c = windowButtons.children[i]
                                if (c === winSlot || c.delegateIndex === undefined)
                                    continue
                                if (c.x + c.width / 2 < center)
                                    count++
                            }
                            windowButtons.targetIndex = count
                            if (Math.abs(p.x - windowButtons.pressX) > 4)
                                didDrag = true
                        }
                        onReleased: (ev) => {
                            if (windowButtons.dragIndex === index) {
                                var from = index
                                var to = windowButtons.targetIndex
                                var dragged = didDrag
                                windowButtons.dragIndex = -1
                                windowButtons.targetIndex = -1
                                didDrag = false
                                App.setTaskbarDrag(false)
                                if (dragged) {
                                    if (from !== to)
                                        App.moveTaskbarWindow(modelData.hwnd, to)
                                    return
                                }
                            } else {
                                App.setTaskbarDrag(false)
                            }
                            if (ev.button === Qt.RightButton) {
                                var gp = mapToGlobal(ev.x, ev.y)
                                App.showContextMenu("window", modelData.hwnd, Math.round(gp.x), Math.round(gp.y))
                            } else {
                                App.taskbarWindowClicked(modelData.hwnd)
                            }
                        }
                        onCanceled: {
                            App.setTaskbarDrag(false)
                            windowButtons.dragIndex = -1
                            windowButtons.targetIndex = -1
                            didDrag = false
                        }
                        onWheel: (wheel) => {
                            App.cycleTaskbarWindow(wheel.angleDelta.y < 0 ? 1 : -1)
                        }
                    }
                }
            }
        }

        // System tray: Wi-Fi / Bluetooth / battery / clock.
        Row {
            id: tray
            anchors.right: parent.right
            anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2

            Item {
                width: 30
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 4
                    radius: Expressive.shapeFull
                    color: chevronMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: "\uE70D"
                    color: Expressive.content
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 12
                }

                MouseArea {
                    id: chevronMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: App.toggleTrayOverflow()
                }
            }

            // Connectivity module: Wi-Fi / Bluetooth / Mobile hotspot merged into one menu.
            Item {
                width: 34
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: Expressive.shapeFull
                    color: connMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: Status.wifiEnabled ? "\uE701"
                        : (Status.bluetoothEnabled ? "\uE702" : "\uE701")
                    color: Expressive.content
                    opacity: (Status.wifiEnabled || Status.bluetoothEnabled || Status.hotspotEnabled)
                        ? 1.0 : 0.38
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 15
                }

                Rectangle {
                    visible: Status.hotspotEnabled
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    anchors.rightMargin: 7
                    anchors.bottomMargin: 8
                    width: 6
                    height: 6
                    radius: Expressive.shapeFull
                    color: App.accentColor
                }

                MouseArea {
                    id: connMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (event) => {
                        var gp = mapToGlobal(event.x, event.y)
                        if (event.button === Qt.RightButton) {
                            App.showContextMenu("connectivity", "", Math.round(gp.x), Math.round(gp.y))
                        } else {
                            App.toggleConnectivity(Math.round(gp.x), Math.round(gp.y))
                        }
                    }
                }
            }

            Item {
                width: 34
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: Expressive.shapeFull
                    color: volMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: Status.volumeMuted ? "\uE74F" : "\uE767"
                    color: Expressive.content
                    opacity: Status.volumeAvailable ? 1.0 : 0.38
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 15
                }

                MouseArea {
                    id: volMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (event) => {
                        if (event.button === Qt.RightButton) {
                            var gp = mapToGlobal(event.x, event.y)
                            App.showContextMenu("volume", "", Math.round(gp.x), Math.round(gp.y))
                        } else {
                            App.toggleFlyout("volume")
                        }
                    }
                    onWheel: (wheel) => {
                        Status.stepVolume(wheel.angleDelta.y > 0 ? 2 : -2)
                        App.showQuickFlyout("volume")
                    }
                }
            }

            Item {
                width: 34
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: Expressive.shapeFull
                    color: brightMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Text {
                    anchors.centerIn: parent
                    text: "\uE706"
                    color: Expressive.content
                    opacity: Status.brightnessSupported ? 1.0 : 0.38
                    font.family: "Segoe MDL2 Assets"
                    font.pixelSize: 15
                }

                MouseArea {
                    id: brightMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (event) => {
                        if (event.button === Qt.RightButton) {
                            var gp = mapToGlobal(event.x, event.y)
                            App.showContextMenu("brightness", "", Math.round(gp.x), Math.round(gp.y))
                        } else {
                            App.toggleFlyout("brightness")
                        }
                    }
                    onWheel: (wheel) => {
                        Status.stepBrightness(wheel.angleDelta.y > 0 ? 5 : -5)
                        App.showQuickFlyout("brightness")
                    }
                }
            }

            Item {
                width: 68
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: Expressive.shapeFull
                    color: batteryMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Row {
                    anchors.centerIn: parent
                    spacing: 5

                    // Battery outline + fill.
                    Item {
                        width: 22
                        height: 12
                        anchors.verticalCenter: parent.verticalCenter

                        Rectangle {
                            anchors.left: parent.left
                            anchors.verticalCenter: parent.verticalCenter
                            width: 20
                            height: 11
                            radius: 3
                            color: "transparent"
                            border.width: 1.5
                            border.color: Expressive.content
                        }

                        Rectangle {
                            x: 3
                            anchors.verticalCenter: parent.verticalCenter
                            width: Status.batteryPercent >= 0
                                ? Math.max(1, 14 * Math.min(1, Status.batteryPercent / 100))
                                : 0
                            height: 6
                            radius: 1.5
                            color: Status.batteryCharging ? App.accentColor : Expressive.content
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.leftMargin: 20
                            anchors.verticalCenter: parent.verticalCenter
                            width: 2
                            height: 5
                            radius: 1
                            color: Expressive.content
                        }
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Status.batteryPercent >= 0 ? Status.batteryPercent + "%" : "—"
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: 11
                        font.weight: 500
                    }
                }

                MouseArea {
                    id: batteryMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (event) => {
                        if (event.button === Qt.RightButton) {
                            var gp = mapToGlobal(event.x, event.y)
                            App.showContextMenu("battery", "", Math.round(gp.x), Math.round(gp.y))
                        } else {
                            App.toggleFlyout("battery")
                        }
                    }
                }
            }

            // Weather (whereami + 上知 data source).
            Item {
                id: weatherItem
                width: Math.max(72, weatherRow.implicitWidth + 18)
                height: 40

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: Expressive.shapeFull
                    color: weatherMouse.containsMouse
                        ? Expressive.withAlpha(Expressive.content, 0.12)
                        : "transparent"
                }

                Row {
                    id: weatherRow
                    anchors.centerIn: parent
                    spacing: 5

                    Text {
                        visible: Weather.hasData
                        anchors.verticalCenter: parent.verticalCenter
                        text: Weather.glyph
                        color: Expressive.content
                        opacity: 0.88
                        font.family: "Segoe MDL2 Assets"
                        font.pixelSize: 14
                    }

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: Weather.summary
                        color: Expressive.content
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.labelMedium.size
                        font.weight: Expressive.type.labelMedium.weight
                    }
                }

                MouseArea {
                    id: weatherMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onClicked: (event) => {
                        if (event.button === Qt.RightButton) {
                            var gp = mapToGlobal(event.x, event.y)
                            App.showContextMenu("weather", "", Math.round(gp.x), Math.round(gp.y))
                        } else {
                            App.toggleFlyout("weather")
                        }
                    }
                }
            }

            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: 84
                spacing: -1

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: win.clockText
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelLarge.size
                    font.weight: Expressive.type.labelLarge.weight
                }

                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignRight
                    text: win.dateText
                    color: Expressive.content
                    opacity: 0.78
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.labelMedium.size
                    font.weight: Expressive.type.labelMedium.weight
                }
            }
        }
    }
}
