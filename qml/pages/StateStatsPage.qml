import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    property date now: new Date()
    property int viewYear: now.getFullYear()
    property int viewMonth: now.getMonth()
    readonly property var summary: buildMonthStats(
        viewYear, viewMonth, App.stateEntries, App.statePresets)

    function pad2(n) {
        return n < 10 ? "0" + n : "" + n
    }

    function buildMonthStats(y, m, list, presets) {
        var prefix = y + "-" + pad2(m + 1)
        var byName = {}
        var order = []
        var daySets = {}
        var p = presets || []
        for (var i = 0; i < p.length; ++i) {
            byName[p[i].name] = {
                name: p[i].name,
                label: p[i].label || p[i].name,
                color: p[i].color,
                count: 0,
                days: 0,
                percent: 0
            }
            order.push(p[i].name)
            daySets[p[i].name] = {}
        }
        var totalCount = 0
        var days = {}
        if (list) {
            for (var j = 0; j < list.length; ++j) {
                var e = list[j]
                if (!e || !e.date || String(e.date).indexOf(prefix) !== 0)
                    continue
                var name = e.state || "happy"
                if (!byName[name]) {
                    byName[name] = {
                        name: name,
                        label: e.stateLabel || name,
                        color: e.colorHex || "#FFB900",
                        count: 0,
                        days: 0,
                        percent: 0
                    }
                    order.push(name)
                    daySets[name] = {}
                }
                byName[name].count += 1
                daySets[name][e.date] = true
                days[e.date] = true
                totalCount += 1
            }
        }
        var active = []
        for (var k = 0; k < order.length; ++k) {
            var st = byName[order[k]]
            if (st.count > 0) {
                st.days = Object.keys(daySets[st.name] || {}).length
                st.percent = totalCount > 0 ? st.count / totalCount : 0
                active.push(st)
            }
        }
        active.sort(function(a, b) {
            if (a.count !== b.count)
                return b.count - a.count
            return a.name < b.name ? -1 : 1
        })
        return {
            active: active,
            totalCount: totalCount,
            activeDays: Object.keys(days).length
        }
    }

    function shiftMonth(delta) {
        var d = new Date(viewYear, viewMonth + delta, 1)
        viewYear = d.getFullYear()
        viewMonth = d.getMonth()
    }

    function resetMonth() {
        var t = new Date()
        now = t
        viewYear = t.getFullYear()
        viewMonth = t.getMonth()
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
                title: "状态统计"
                subtitle: "按本月状态记录次数统计"
                showBack: true
                onBackClicked: App.closePage()
            }

            Item { width: 1; height: 8 }

            Row {
                spacing: 10

                Button {
                    text: "‹ 上月"
                    buttonRole: 2
                    onClicked: page.shiftMonth(-1)
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: page.viewYear + "年" + (page.viewMonth + 1) + "月"
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.titleMedium.size
                    font.weight: Expressive.type.titleMedium.weight
                }

                Button {
                    text: "下月 ›"
                    buttonRole: 2
                    onClicked: page.shiftMonth(1)
                }

                Button {
                    text: "本月"
                    buttonRole: 2
                    onClicked: page.resetMonth()
                }
            }

            Row {
                spacing: 16

                Rectangle {
                    width: (col.width - 32) / 3
                    height: 112
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerLowLight
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                    Column {
                        x: 20
                        y: 18
                        width: parent.width - 40
                        spacing: 4

                        Text {
                            text: "状态记录"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            text: page.summary.totalCount + " 条"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: 28
                            font.weight: 500
                        }
                        Text {
                            text: page.summary.activeDays + " 天有记录"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }
                }

                Rectangle {
                    width: (col.width - 32) / 3
                    height: 112
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerLowLight
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                    Column {
                        x: 20
                        y: 18
                        width: parent.width - 40
                        spacing: 4

                        Text {
                            text: "记录天数"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            text: page.summary.activeDays + " 天"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: 28
                            font.weight: 500
                        }
                        Text {
                            text: page.summary.activeDays > 0
                                ? "日均 " + (Math.round(page.summary.totalCount
                                                        / page.summary.activeDays * 10) / 10) + " 条"
                                : "按有记录的天数"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }
                }

                Rectangle {
                    width: (col.width - 32) / 3
                    height: 112
                    radius: Expressive.shapeLg
                    color: Expressive.surfaceContainerLowLight
                    border.width: 1
                    border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                    Column {
                        x: 20
                        y: 18
                        width: parent.width - 40
                        spacing: 4

                        Text {
                            text: "使用状态"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                        Text {
                            text: page.summary.active.length + " 种"
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: 28
                            font.weight: 500
                        }
                        Text {
                            text: "按状态统计"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.caption.size
                        }
                    }
                }
            }

            Rectangle {
                width: col.width
                height: distributionColumn.implicitHeight + 40
                radius: Expressive.shapeLg
                color: Expressive.surfaceContainerLowLight
                border.width: 1
                border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                Column {
                    id: distributionColumn
                    x: 20
                    y: 20
                    width: parent.width - 40
                    spacing: 12

                    Text {
                        text: "状态分布（按记录次数）"
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.titleMedium.size
                        font.weight: Expressive.type.titleMedium.weight
                    }

                    Text {
                        visible: page.summary.totalCount === 0
                        text: "这个月还没有状态"
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                    }

                    Rectangle {
                        visible: page.summary.totalCount > 0
                        width: parent.width
                        height: 18
                        radius: Expressive.shapeFull
                        color: Expressive.withAlpha(Expressive.contentLight, 0.08)
                        clip: true

                        Row {
                            width: parent.width
                            height: parent.height
                            spacing: 0

                            Repeater {
                                model: page.summary.active
                                delegate: Rectangle {
                                    width: modelData.percent * parent.width
                                    height: parent.height
                                    color: modelData.color
                                }
                            }
                        }
                    }

                    Flow {
                        visible: page.summary.active.length > 0
                        width: parent.width
                        spacing: 16

                        Repeater {
                            model: page.summary.active
                            delegate: Row {
                                spacing: 6

                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 10
                                    height: 10
                                    radius: Expressive.shapeFull
                                    color: modelData.color
                                }

                                Text {
                                    text: modelData.label + " "
                                        + Math.round(modelData.percent * 100) + "%"
                                    color: Expressive.contentVariantLight
                                    font.family: Expressive.fontFamily
                                    font.pixelSize: Expressive.type.labelMedium.size
                                }
                            }
                        }
                    }
                }
            }

            Text {
                visible: page.summary.active.length > 0
                text: "按状态明细"
                color: Expressive.contentLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.titleMedium.size
                font.weight: Expressive.type.titleMedium.weight
            }

            Column {
                width: col.width
                spacing: 8

                Repeater {
                    model: page.summary.active
                    delegate: Rectangle {
                        width: col.width
                        height: 64
                        radius: Expressive.shapeMd
                        color: Expressive.surfaceContainerLowLight
                        border.width: 1
                        border.color: Expressive.withAlpha(Expressive.outlineVariantLight, 0.5)

                        Rectangle {
                            x: 16
                            anchors.verticalCenter: parent.verticalCenter
                            width: 10
                            height: 36
                            radius: 5
                            color: modelData.color
                        }

                        Text {
                            x: 40
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.label
                            color: Expressive.contentLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.bodyMedium.size
                            font.weight: 500
                        }

                        Text {
                            anchors.right: parent.right
                            anchors.rightMargin: 16
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.count + " 条 · " + modelData.days + " 天 · "
                                + Math.round(modelData.percent * 100) + "%"
                            color: Expressive.contentVariantLight
                            font.family: Expressive.fontFamily
                            font.pixelSize: Expressive.type.labelMedium.size
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            anchors.leftMargin: 40
                            anchors.rightMargin: 16
                            anchors.bottomMargin: 8
                            height: 3
                            radius: 2
                            color: Expressive.withAlpha(Expressive.contentLight, 0.08)

                            Rectangle {
                                width: parent.width * modelData.percent
                                height: parent.height
                                radius: parent.radius
                                color: modelData.color
                            }
                        }
                    }
                }
            }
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
