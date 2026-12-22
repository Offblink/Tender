import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    property string tab: "gantt"
    property string tipText: ""
    property real tipX: 0
    property real tipY: 0

    function pad2(n) {
        return n < 10 ? "0" + n : "" + n
    }

    function formatDuration(seconds) {
        seconds = Math.max(0, Math.floor(seconds || 0))
        var hours = Math.floor(seconds / 3600)
        var rem = seconds % 3600
        var minutes = Math.floor(rem / 60)
        var secs = rem % 60
        if (hours > 0)
            return hours + " 小时 " + minutes + " 分"
        if (minutes > 0)
            return minutes + " 分 " + secs + " 秒"
        return secs + " 秒"
    }

    function segTimeText(seg) {
        if (!seg)
            return ""
        if (seg.seconds < 60)
            return seg.start + " - " + seg.end
        return String(seg.start).substring(0, 5) + " - " + String(seg.end).substring(0, 5)
    }

    function weekLabel(dateStr) {
        var parts = String(dateStr).split("-")
        if (parts.length !== 3)
            return dateStr
        var d = new Date(Number(parts[0]), Number(parts[1]) - 1, Number(parts[2]))
        var now = new Date()
        var todayStr = now.getFullYear() + "-" + pad2(now.getMonth() + 1) + "-" + pad2(now.getDate())
        if (dateStr === todayStr)
            return "今天"
        var weekdays = ["周日", "周一", "周二", "周三", "周四", "周五", "周六"]
        return weekdays[d.getDay()] + " " + (d.getMonth() + 1) + " 月 " + d.getDate() + " 日"
    }

    function showTip(text, x, y) {
        page.tipText = text
        page.tipX = Math.max(12, Math.min(x + 14, page.width - 360))
        page.tipY = Math.max(12, y - 40)
    }

    function breakdownMax() {
        var m = 0
        var list = Usage.todayBreakdown || []
        for (var i = 0; i < list.length; ++i) {
            var s = list[i].seconds || 0
            if (s > m)
                m = s
        }
        return Math.max(1, m)
    }

    Component.onCompleted: Usage.refresh()

    Timer {
        interval: 10000
        repeat: true
        running: true
        onTriggered: Usage.refresh()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 120
        clip: true

        Column {
            id: col
            x: 48
            y: 32
            width: flick.width - 96
            spacing: 16

            PageHeader {
                width: parent.width
                title: "凤辣子 · 使用时长"
                subtitle: "前台应用使用时长统计 · 今日精确时段"
                showBack: true
                onBackClicked: App.pageBack()
            }

            Item { width: 1; height: 4 }

            Row {
                spacing: 8

                Button {
                    text: "使用时段"
                    buttonRole: page.tab === "gantt" ? 1 : 2
                    onClicked: page.tab = "gantt"
                }
                Button {
                    text: "各应用"
                    buttonRole: page.tab === "apps" ? 1 : 2
                    onClicked: page.tab = "apps"
                }
                Button {
                    text: "近 7 天"
                    buttonRole: page.tab === "week" ? 1 : 2
                    onClicked: page.tab = "week"
                }
            }

            Rectangle {
                width: col.width
                height: 120
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Item {
                    anchors.fill: parent
                    anchors.margins: 20

                    Text {
                        x: 0
                        y: 0
                        text: "今日总时长"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Text {
                        x: 0
                        y: 18
                        text: Usage.enabled ? Usage.todayText : "—"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: 30
                        font.weight: 500
                    }

                    Text {
                        x: 0
                        anchors.bottom: parent.bottom
                        width: parent.width - 340
                        elide: Text.ElideRight
                        text: !Usage.enabled
                              ? "统计已关闭"
                              : (Usage.currentApp.length > 0
                                 ? "当前：" + Usage.currentApp
                                 : "当前：无前台应用")
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }

                    Row {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 16

                        Button {
                            visible: Usage.enabled
                            text: Usage.paused ? "继续统计" : "暂停统计"
                            buttonRole: 2
                            onClicked: Usage.setPaused(!Usage.paused)
                        }

                        Row {
                            spacing: 8
                            anchors.verticalCenter: parent.verticalCenter

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: "启用统计"
                                color: Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }

                            Toggle {
                                checked: Usage.enabled
                                onToggled: (c) => Usage.setEnabled(c)
                            }
                        }
                    }
                }
            }

            // ----- 使用时段 -----
            Text {
                visible: page.tab === "gantt" && Usage.todayApps.length === 0
                width: col.width
                horizontalAlignment: Text.AlignHCenter
                text: "今日还没有使用记录"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Rectangle {
                visible: page.tab === "gantt" && Usage.todayApps.length > 0
                width: col.width
                height: ganttCol.implicitHeight + 40
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: ganttCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 10

                    Row {
                        width: parent.width

                        Text {
                            text: "使用时段"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.titleMedium.size
                            font.weight: Expressive.type.titleMedium.weight
                        }

                        Item { width: 12; height: 1 }

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "横轴为 24 小时"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }

                    Item {
                        id: axisItem
                        width: parent.width
                        height: 18
                        readonly property real nameW: 180
                        readonly property real plotX: nameW
                        readonly property real plotW: Math.max(1, width - plotX - 12)

                        Repeater {
                            model: [0, 6, 12, 18, 24]
                            delegate: Text {
                                text: String(modelData)
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                                x: {
                                    if (modelData === 0)
                                        return axisItem.plotX
                                    if (modelData === 24)
                                        return axisItem.plotX + axisItem.plotW - width
                                    return axisItem.plotX + axisItem.plotW * modelData / 24 - width / 2
                                }
                            }
                        }
                    }

                    Repeater {
                        model: Usage.todayApps
                        delegate: Item {
                            id: ganttRow
                            width: ganttCol.width
                            height: 34
                            property var appEntry: modelData
                            readonly property string displayName: appEntry.display_name
                                || appEntry.app_name || appEntry.app_path || ""
                            readonly property real nameW: 180

                            Image {
                                id: rowIcon
                                x: 0
                                anchors.verticalCenter: parent.verticalCenter
                                width: 18
                                height: 18
                                sourceSize.width: 32
                                sourceSize.height: 32
                                smooth: true
                                fillMode: Image.PreserveAspectFit
                                source: ganttRow.appEntry.icon_key
                                    && ganttRow.appEntry.icon_key.length > 0
                                    ? "image://icon/" + ganttRow.appEntry.icon_key : ""
                                visible: status === Image.Ready
                            }

                            Rectangle {
                                visible: !rowIcon.visible
                                x: 0
                                anchors.verticalCenter: parent.verticalCenter
                                width: 18
                                height: 18
                                radius: 4
                                color: Expressive.withAlpha(Expressive.content, 0.12)

                                Text {
                                    anchors.centerIn: parent
                                    text: ganttRow.displayName.length > 0
                                        ? ganttRow.displayName.substring(0, 1).toUpperCase() : "?"
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: 10
                                }
                            }

                            Text {
                                x: 26
                                anchors.verticalCenter: parent.verticalCenter
                                width: ganttRow.nameW - 32
                                text: ganttRow.displayName
                                elide: Text.ElideRight
                                color: Expressive.contentLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.bodyMedium.size
                            }

                            Item {
                                id: trackArea
                                x: ganttRow.nameW
                                width: Math.max(1, ganttRow.width - trackArea.x - 12)
                                height: 18
                                anchors.verticalCenter: parent.verticalCenter

                                Rectangle {
                                    anchors.fill: parent
                                    radius: 4
                                    color: Expressive.withAlpha(Expressive.content, 0.08)
                                }

                                Repeater {
                                    model: ganttRow.appEntry.segments
                                    delegate: Rectangle {
                                        id: segmentRect
                                        property var seg: modelData
                                        x: (seg.start_min / 1440) * trackArea.width
                                        width: Math.max(2,
                                            ((seg.end_min - seg.start_min) / 1440) * trackArea.width)
                                        height: 10
                                        anchors.verticalCenter: parent.verticalCenter
                                        radius: 4
                                        color: App.accentColor

                                        MouseArea {
                                            anchors.fill: parent
                                            hoverEnabled: true

                                            function updateTip(mouse) {
                                                if (!segmentRect.seg)
                                                    return
                                                var pos = mapToItem(page, mouse.x, mouse.y)
                                                page.showTip(ganttRow.displayName + " · "
                                                    + page.segTimeText(segmentRect.seg) + " · "
                                                    + page.formatDuration(segmentRect.seg.seconds),
                                                    pos.x, pos.y)
                                            }

                                            onEntered: (mouse) => updateTip(mouse)
                                            onPositionChanged: (mouse) => updateTip(mouse)
                                            onExited: page.tipText = ""
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // ----- 各应用 -----
            Text {
                visible: page.tab === "apps" && Usage.todayBreakdown.length === 0
                width: col.width
                horizontalAlignment: Text.AlignHCenter
                text: "今日还没有使用记录"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }

            Rectangle {
                visible: page.tab === "apps" && Usage.todayBreakdown.length > 0
                width: col.width
                height: appsCol.implicitHeight + 40
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: appsCol
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 14

                    Repeater {
                        model: Usage.todayBreakdown
                        delegate: Column {
                            id: appRow
                            width: appsCol.width
                            spacing: 6
                            property var entry: modelData
                            readonly property string displayName: entry.display_name
                                || entry.app_name || entry.app_path || ""

                            Item {
                                width: parent.width
                                height: 24

                                Image {
                                    id: appIcon
                                    x: 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 18
                                    height: 18
                                    sourceSize.width: 32
                                    sourceSize.height: 32
                                    smooth: true
                                    fillMode: Image.PreserveAspectFit
                                    source: appRow.entry.icon_key
                                        && appRow.entry.icon_key.length > 0
                                        ? "image://icon/" + appRow.entry.icon_key : ""
                                    visible: status === Image.Ready
                                }

                                Rectangle {
                                    visible: !appIcon.visible
                                    x: 0
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 18
                                    height: 18
                                    radius: 4
                                    color: Expressive.withAlpha(Expressive.content, 0.12)

                                    Text {
                                        anchors.centerIn: parent
                                        text: appRow.displayName.length > 0
                                            ? appRow.displayName.substring(0, 1).toUpperCase() : "?"
                                        color: Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: 10
                                    }
                                }

                                Text {
                                    x: 26
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 26 - 140
                                    text: appRow.displayName
                                    elide: Text.ElideRight
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                    font.weight: 500
                                }

                                Text {
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: page.formatDuration(appRow.entry.seconds)
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                }
                            }

                            Rectangle {
                                width: parent.width
                                height: 6
                                radius: 3
                                color: Expressive.withAlpha(Expressive.content, 0.08)

                                Rectangle {
                                    width: parent.width * Math.max(0, Math.min(1,
                                        appRow.entry.seconds / page.breakdownMax()))
                                    height: parent.height
                                    radius: parent.radius
                                    color: App.accentColor
                                }
                            }
                        }
                    }
                }
            }

            // ----- 近 7 天 -----
            Column {
                visible: page.tab === "week"
                width: col.width
                spacing: 10

                Repeater {
                    model: Usage.sevenDays
                    delegate: Rectangle {
                        id: dayCard
                        property var dayData: modelData
                        width: col.width
                        height: dayCol.implicitHeight + 32
                        radius: Expressive.shapeLg
                        color: Expressive.surfaceContainerLowLight
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                        Column {
                            id: dayCol
                            x: 20
                            y: 16
                            width: parent.width - 40
                            spacing: 8

                            Item {
                                width: parent.width
                                height: 24

                                Text {
                                    anchors.left: parent.left
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: page.weekLabel(dayCard.dayData.date)
                                    color: Expressive.contentLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.bodyMedium.size
                                    font.weight: 500
                                }

                                Text {
                                    anchors.right: parent.right
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: page.formatDuration(dayCard.dayData.seconds)
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                }
                            }

                            Text {
                                visible: !dayCard.dayData.top || dayCard.dayData.top.length === 0
                                text: "无使用记录"
                                color: Expressive.contentVariantLight
                                font.family: Expressive.fontFamily
                                font.pixelSize: Expressive.type.caption.size
                            }

                            Repeater {
                                model: dayCard.dayData.top || []
                                delegate: Item {
                                    id: topRow
                                    property var topEntry: modelData
                                    width: dayCol.width
                                    height: 22
                                    readonly property string displayName: topEntry.display_name
                                        || topEntry.app_name || topEntry.app_path || ""

                                    Image {
                                        id: topIcon
                                        x: 0
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 18
                                        height: 18
                                        sourceSize.width: 32
                                        sourceSize.height: 32
                                        smooth: true
                                        fillMode: Image.PreserveAspectFit
                                        source: topRow.topEntry.icon_key
                                            && topRow.topEntry.icon_key.length > 0
                                            ? "image://icon/" + topRow.topEntry.icon_key : ""
                                        visible: status === Image.Ready
                                    }

                                    Rectangle {
                                        visible: !topIcon.visible
                                        x: 0
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 18
                                        height: 18
                                        radius: 4
                                        color: Expressive.withAlpha(Expressive.content, 0.12)

                                        Text {
                                            anchors.centerIn: parent
                                            text: topRow.displayName.length > 0
                                                ? topRow.displayName.substring(0, 1).toUpperCase() : "?"
                                            color: Expressive.contentVariantLight
                                            font.family: Expressive.fontFamily
                                            font.pixelSize: 10
                                        }
                                    }

                                    Text {
                                        x: 26
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 26 - 100
                                        text: topRow.displayName
                                        elide: Text.ElideRight
                                        color: Expressive.contentLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.bodyMedium.size
                                    }

                                    Text {
                                        anchors.right: parent.right
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: page.formatDuration(topRow.topEntry.seconds)
                                        color: Expressive.contentVariantLight
                                        font.family: Expressive.fontFamily
                                        font.pixelSize: Expressive.type.labelMedium.size
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    Rectangle {
        visible: page.tipText.length > 0
        x: page.tipX
        y: page.tipY
        width: tipLabel.implicitWidth + 20
        height: 28
        radius: 8
        color: Expressive.surfaceContainerHighest
        border.width: 1
        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.6)
        z: 200

        Text {
            id: tipLabel
            anchors.centerIn: parent
            text: page.tipText
            color: Expressive.contentLight
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
        }
    }
}
