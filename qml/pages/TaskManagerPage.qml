import QtQuick
import Wag

Rectangle {
    id: page
    color: Expressive.paper

    property var rows: []
    property var order: []
    property string query: ""
    property string sortKey: "name"
    property int selectedPid: -1
    property string selectedName: ""
    property int processCount: 0
    property int pendingPid: -1

    function fmtMemory(mb) {
        if (mb >= 1024)
            return (mb / 1024).toFixed(1) + " GB"
        return Math.round(mb) + " MB"
    }

    function sortTasks(list) {
        list.sort(function(a, b) {
            if (sortKey === "name") {
                var na = String(a.name).toLowerCase()
                var nb = String(b.name).toLowerCase()
                if (na !== nb)
                    return na < nb ? -1 : 1
            } else if (sortKey === "memory") {
                if (a.memoryMb !== b.memoryMb)
                    return b.memoryMb - a.memoryMb
            } else {
                if (a.cpu !== b.cpu)
                    return b.cpu - a.cpu
                if (a.memoryMb !== b.memoryMb)
                    return b.memoryMb - a.memoryMb
            }
            return a.pid - b.pid
        })
    }

    function rebuild(keepOrder, keepScroll) {
        var savedY = keepScroll ? list.contentY : 0
        var src = App.taskManagerTasks || []
        var q = query.trim().toLowerCase()
        var filtered = []
        var byPid = {}
        for (var i = 0; i < src.length; ++i) {
            var t = src[i]
            if (q.length > 0
                && String(t.name).toLowerCase().indexOf(q) < 0
                && String(t.pid).indexOf(q) < 0)
                continue
            filtered.push(t)
            byPid[t.pid] = t
        }
        var out = []
        if (keepOrder && order.length > 0) {
            var seen = {}
            for (var k = 0; k < order.length; ++k) {
                var pid = order[k]
                if (byPid[pid] !== undefined) {
                    out.push(byPid[pid])
                    seen[pid] = true
                }
            }
            var fresh = []
            for (var m = 0; m < filtered.length; ++m) {
                if (!seen[filtered[m].pid])
                    fresh.push(filtered[m])
            }
            sortTasks(fresh)
            for (var n = 0; n < fresh.length; ++n)
                out.push(fresh[n])
        } else {
            sortTasks(filtered)
            out = filtered
        }
        var nextOrder = []
        for (var p = 0; p < out.length; ++p)
            nextOrder.push(out[p].pid)
        order = nextOrder
        rows = out
        if (keepScroll) {
            list.contentY = savedY
            Qt.callLater(function() {
                if (list)
                    list.contentY = savedY
            })
        } else {
            list.contentY = 0
        }
        processCount = src.length
        var alive = false
        for (var j = 0; j < src.length; ++j) {
            if (src[j].pid === selectedPid) {
                alive = true
                break
            }
        }
        if (!alive) {
            selectedPid = -1
            selectedName = ""
        }
    }

    function requestEnd() {
        if (selectedPid <= 0)
            return
        pendingPid = selectedPid
        confirmDialog.show("结束任务",
            "结束 " + selectedName + "（PID " + selectedPid + "）吗？未保存的工作会丢失。",
            "结束任务", "取消")
    }

    Component.onCompleted: rebuild(false, false)

    Connections {
        target: App
        function onTaskManagerChanged() {
            rebuild(true, true)
        }
    }

    Item {
        id: content
        anchors.fill: parent
        anchors.leftMargin: 48
        anchors.rightMargin: 48
        anchors.topMargin: 32
        anchors.bottomMargin: 24

        PageHeader {
            id: header
            width: parent.width
            title: "任务管理器"
            subtitle: processCount + " 个进程"
            showBack: true
            onBackClicked: App.closePage()
        }

        Row {
            id: summary
            anchors.top: header.bottom
            anchors.topMargin: 12
            spacing: 48

            Column {
                spacing: 2
                Text {
                    text: "系统 CPU"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                    font.weight: Expressive.type.caption.weight
                }
                Text {
                    text: App.taskManagerCpu + "%"
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.headline.size
                    font.weight: Expressive.type.headline.weight
                }
            }

            Column {
                spacing: 4
                Text {
                    text: "内存"
                    color: Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                    font.weight: Expressive.type.caption.weight
                }
                Text {
                    text: page.fmtMemory(App.taskManagerMemoryUsedMb) + " / "
                          + page.fmtMemory(App.taskManagerMemoryTotalMb)
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.subtitle.size
                    font.weight: Expressive.type.subtitle.weight
                }
                ProgressBar {
                    width: 220
                    height: 4
                    value: App.taskManagerMemoryTotalMb > 0
                        ? App.taskManagerMemoryUsedMb / App.taskManagerMemoryTotalMb : 0
                }
            }
        }

        Row {
            id: controls
            anchors.top: summary.bottom
            anchors.topMargin: 20
            width: parent.width
            spacing: 12

            SearchBox {
                id: searchBox
                width: 340
                placeholderText: "搜索进程名称或 PID"
                onEdited: (value) => {
                    page.query = value
                    page.rebuild(false, false)
                }
            }

            Button {
                id: endButton
                text: "结束任务"
                buttonRole: 2
                enabled: page.selectedPid > 0
                onClicked: page.requestEnd()
            }

            Text {
                width: Math.max(0, controls.width - searchBox.width - endButton.width - 24)
                height: 48
                verticalAlignment: Text.AlignVCenter
                visible: App.taskManagerError.length > 0
                text: App.taskManagerError
                elide: Text.ElideRight
                color: Expressive.error
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }
        }

        Row {
            id: tableHeader
            anchors.top: controls.bottom
            anchors.topMargin: 18
            width: parent.width
            height: 28
            readonly property int cpuWidth: 110
            readonly property int memoryWidth: 146

            Item {
                width: parent.width - parent.cpuWidth - parent.memoryWidth
                height: parent.height

                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "名称"
                    color: page.sortKey === "name" ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                    font.weight: Expressive.type.caption.weight
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        page.sortKey = "name"
                        page.rebuild(false, false)
                    }
                }
            }

            Item {
                width: parent.cpuWidth
                height: parent.height

                Text {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: "CPU"
                    color: page.sortKey === "cpu" ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                    font.weight: Expressive.type.caption.weight
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        page.sortKey = "cpu"
                        page.rebuild(false, false)
                    }
                }
            }

            Item {
                width: parent.memoryWidth
                height: parent.height

                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    text: "内存"
                    color: page.sortKey === "memory" ? Expressive.primaryLight : Expressive.contentVariantLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                    font.weight: Expressive.type.caption.weight
                }
                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        page.sortKey = "memory"
                        page.rebuild(false, false)
                    }
                }
            }
        }

        ListView {
            id: list
            anchors.top: tableHeader.bottom
            anchors.topMargin: 4
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            clip: true
            model: page.rows
            spacing: 2
            focus: true

            Keys.onDeletePressed: page.requestEnd()

            delegate: Rectangle {
                id: taskRow
                width: list.width
                height: 56
                radius: Expressive.shapeMd
                color: page.selectedPid === modelData.pid
                    ? Expressive.withAlpha(App.accentColor, 0.16)
                    : (rowMouse.containsMouse
                       ? Expressive.withAlpha(Expressive.contentLight, 0.06)
                       : "transparent")

                Behavior on color {
                    ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                }

                Image {
                    id: taskIcon
                    visible: modelData.iconKey.length > 0
                    source: visible ? "image://icon/" + modelData.iconKey : ""
                    width: 24
                    height: 24
                    anchors.left: parent.left
                    anchors.leftMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }

                Column {
                    anchors.left: taskIcon.visible ? taskIcon.right : parent.left
                    anchors.leftMargin: taskIcon.visible ? 12 : 16
                    anchors.right: cpuCell.left
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2

                    Text {
                        width: parent.width
                        text: modelData.name
                        elide: Text.ElideRight
                        color: Expressive.contentLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.bodyMedium.size
                        font.weight: Expressive.type.bodyMedium.weight
                    }
                    Text {
                        text: "PID " + modelData.pid
                        color: Expressive.contentVariantLight
                        font.family: Expressive.fontFamily
                        font.pixelSize: Expressive.type.caption.size
                    }
                }

                Text {
                    id: cpuCell
                    width: tableHeader.cpuWidth
                    anchors.right: memCell.left
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    text: Number(modelData.cpu).toFixed(1) + "%"
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                Text {
                    id: memCell
                    width: tableHeader.memoryWidth - 16
                    anchors.right: parent.right
                    anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    text: page.fmtMemory(modelData.memoryMb)
                    color: Expressive.contentLight
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                }

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        page.selectedPid = modelData.pid
                        page.selectedName = modelData.name
                        list.forceActiveFocus()
                    }
                    onDoubleClicked: {
                        page.selectedPid = modelData.pid
                        page.selectedName = modelData.name
                        page.requestEnd()
                    }
                }
            }

            Text {
                anchors.centerIn: parent
                visible: list.count === 0
                text: page.query.length > 0 ? "没有匹配的进程" : "没有可显示的进程"
                color: Expressive.contentVariantLight
                font.family: Expressive.fontFamily
                font.pixelSize: Expressive.type.bodyMedium.size
            }
        }
    }

    Dialog {
        id: confirmDialog
        anchors.fill: parent
        onAccepted: {
            var pid = page.pendingPid
            page.pendingPid = -1
            if (pid > 0 && App.endTask(pid)) {
                page.selectedPid = -1
                page.selectedName = ""
            }
        }
    }
}
