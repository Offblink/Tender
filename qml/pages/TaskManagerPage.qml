import QtQuick
import Tender

Rectangle {
    id: page
    color: Expressive.paper

    property var rows: []
    property var lastOrder: ({})
    property var collapsed: ({})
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

    function compareTasks(a, b) {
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
    }

    function sortSiblings(siblings, keepOrder, prevIndex) {
        siblings.sort(function(a, b) {
            if (keepOrder) {
                var ia = prevIndex[a.pid]
                var ib = prevIndex[b.pid]
                var ha = ia !== undefined
                var hb = ib !== undefined
                if (ha && hb) {
                    if (ia !== ib)
                        return ia - ib
                } else if (ha !== hb) {
                    return ha ? -1 : 1
                }
            }
            return compareTasks(a, b)
        })
        for (var i = 0; i < siblings.length; ++i) {
            if (siblings[i].children.length > 0)
                sortSiblings(siblings[i].children, keepOrder, prevIndex)
        }
    }

    function markMatches(node, q) {
        var matched = String(node.name).toLowerCase().indexOf(q) >= 0
            || String(node.pid).indexOf(q) >= 0
        node.selfMatch = matched
        var any = matched
        for (var i = 0; i < node.children.length; ++i) {
            if (markMatches(node.children[i], q))
                any = true
        }
        node.subtreeMatch = any
        return any
    }

    function flattenNode(node, depth, ancestorMatched, q, collapsedMap, out) {
        var show = q.length === 0 || ancestorMatched || node.selfMatch || node.subtreeMatch
        if (!show)
            return
        var hasChildren = node.children.length > 0
        var isCollapsed = collapsedMap[node.pid] === true
        out.push({
            pid: node.pid,
            parentPid: node.parentPid,
            name: node.name,
            iconKey: node.iconKey,
            cpu: node.cpu,
            memoryMb: node.memoryMb,
            depth: depth,
            hasChildren: hasChildren,
            collapsed: q.length === 0 ? isCollapsed : false
        })
        if (!hasChildren)
            return
        if (q.length > 0) {
            var childAncestor = ancestorMatched || node.selfMatch
            for (var i = 0; i < node.children.length; ++i) {
                var child = node.children[i]
                if (childAncestor || child.selfMatch || child.subtreeMatch)
                    flattenNode(child, depth + 1, childAncestor, q, collapsedMap, out)
            }
        } else if (!isCollapsed) {
            for (var c = 0; c < node.children.length; ++c)
                flattenNode(node.children[c], depth + 1, false, q, collapsedMap, out)
        }
    }

    function rebuild(keepOrder, keepScroll) {
        var savedY = keepScroll ? list.contentY : 0
        var src = App.taskManagerTasks || []
        var q = query.trim().toLowerCase()
        var nodes = {}
        var nodeList = []
        for (var i = 0; i < src.length; ++i) {
            var t = src[i]
            var node = {
                pid: t.pid,
                parentPid: t.parentPid !== undefined ? t.parentPid : 0,
                name: t.name,
                iconKey: t.iconKey,
                cpu: t.cpu,
                memoryMb: t.memoryMb,
                children: [],
                selfMatch: false,
                subtreeMatch: false
            }
            nodes[t.pid] = node
            nodeList.push(node)
        }

        var roots = []
        for (var n = 0; n < nodeList.length; ++n) {
            var item = nodeList[n]
            var attach = false
            var parentPid = item.parentPid
            if (parentPid > 0 && parentPid !== item.pid && nodes[parentPid] !== undefined) {
                var cur = parentPid
                var hops = 0
                var cycle = false
                while (cur !== undefined && nodes[cur] !== undefined && hops < nodeList.length) {
                    if (cur === item.pid) {
                        cycle = true
                        break
                    }
                    cur = nodes[cur].parentPid
                    hops++
                }
                if (!cycle) {
                    nodes[parentPid].children.push(item)
                    attach = true
                }
            }
            if (!attach)
                roots.push(item)
        }

        sortSiblings(roots, keepOrder, keepOrder ? lastOrder : ({}))
        if (q.length > 0) {
            for (var r = 0; r < roots.length; ++r)
                markMatches(roots[r], q)
        }

        var out = []
        for (var k = 0; k < roots.length; ++k)
            flattenNode(roots[k], 0, false, q, collapsed, out)

        var nextOrder = {}
        for (var o = 0; o < out.length; ++o)
            nextOrder[out[o].pid] = o
        lastOrder = nextOrder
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

    function toggleCollapse(pid) {
        var next = {}
        for (var key in collapsed)
            next[key] = collapsed[key]
        next[pid] = !next[pid]
        collapsed = next
        rebuild(true, true)
    }

    function descendantCount(pid) {
        var src = App.taskManagerTasks || []
        var children = {}
        for (var i = 0; i < src.length; ++i) {
            var t = src[i]
            var pp = t.parentPid !== undefined ? t.parentPid : 0
            if (pp > 0 && pp !== t.pid) {
                if (children[pp] === undefined)
                    children[pp] = []
                children[pp].push(t.pid)
            }
        }
        var count = 0
        var seen = {}
        seen[pid] = true
        var stack = [pid]
        while (stack.length > 0) {
            var current = stack.pop()
            var list = children[current]
            if (list === undefined)
                continue
            for (var j = 0; j < list.length; ++j) {
                var child = list[j]
                if (!seen[child]) {
                    seen[child] = true
                    count++
                    stack.push(child)
                }
            }
        }
        return count
    }

    function requestEnd() {
        if (selectedPid <= 0)
            return
        pendingPid = selectedPid
        var count = descendantCount(selectedPid)
        var suffix = count > 0 ? " 及其 " + count + " 个子进程" : ""
        confirmDialog.show("结束任务",
            "结束 " + selectedName + "（PID " + selectedPid + "）" + suffix +
                " 吗？未保存的工作会丢失。",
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
            onBackClicked: App.pageBack()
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

                MouseArea {
                    id: rowMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: {
                        page.selectedPid = modelData.pid
                        page.selectedName = modelData.name
                        list.forceActiveFocus()
                        if (modelData.hasChildren)
                            page.toggleCollapse(modelData.pid)
                    }
                }

                Item {
                    id: chevronSlot
                    x: 12 + modelData.depth * 22
                    width: 20
                    height: 32
                    anchors.verticalCenter: parent.verticalCenter
                    visible: modelData.hasChildren
                    z: 2

                    Text {
                        anchors.centerIn: parent
                        text: modelData.collapsed ? "\u25B8" : "\u25BE"
                        color: chevronMouse.containsMouse ? App.accentColor : Expressive.contentVariantLight
                        scale: chevronMouse.containsMouse ? 1.18 : 1.0
                        font.family: Expressive.fontFamily
                        font.pixelSize: 14

                        Behavior on color {
                            ColorAnimation { duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects }
                        }
                        Behavior on scale {
                            enabled: !App.reducedMotion
                            NumberAnimation { duration: 160; easing.type: Easing.OutBack; easing.overshoot: 1.12 }
                        }
                    }

                    MouseArea {
                        id: chevronMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: page.toggleCollapse(modelData.pid)
                    }
                }

                Image {
                    id: taskIcon
                    visible: modelData.iconKey.length > 0
                    source: visible ? "image://icon/" + modelData.iconKey : ""
                    width: 24
                    height: 24
                    sourceSize.width: 36
                    sourceSize.height: 36
                    anchors.left: parent.left
                    anchors.leftMargin: 12 + modelData.depth * 22 + 20
                    anchors.verticalCenter: parent.verticalCenter
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                }

                Column {
                    anchors.left: taskIcon.visible ? taskIcon.right : parent.left
                    anchors.leftMargin: taskIcon.visible ? 10 : (12 + modelData.depth * 22 + 20 + 2)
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

        ScrollBar {
            target: list
            anchors.top: list.top
            anchors.bottom: list.bottom
            anchors.right: parent.right
            anchors.rightMargin: -36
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
