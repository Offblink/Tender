import QtQuick
import QtQuick.Window
import Tender

// Tender desktop icon layer (D1–D4): full-screen tool window parked at the
// bottom of the z-order (owned by Progman by DesktopShellHost) while the native
// SHELLDLL_DefView is hidden. Every glyph is self-drawn (FileGlyph).
Window {
    id: win
    objectName: "desktopLayer"
    flags: Qt.Tool | Qt.FramelessWindowHint
    color: "transparent"
    visibility: Window.Hidden
    width: 1280
    height: 800

    readonly property int cellW: Desktop.cellWidth
    readonly property int cellH: Desktop.cellHeight
    readonly property int pad: Desktop.padding
    readonly property int cols: Desktop.columns
    readonly property var items: Desktop.items
    readonly property var positions: Desktop.positions
    readonly property var selectedPaths: Desktop.selectedPaths
    readonly property var cutPaths: Desktop.cutPaths
    readonly property bool autoArrangeValue: Desktop.autoArrange
    readonly property bool pagingEnabled: Desktop.pagingEnabled
    readonly property int pageCount: Desktop.pageCount
    readonly property int currentPage: Desktop.currentPage
    // Continuous page offset: integer at rest, fractional while sliding.
    property real pageOffset: 0
    property real pageOverscroll: 0
    property int pageBounceDir: 0
    property bool pageBouncing: false
    property bool pageAnimEnabled: true
    readonly property real pageBouncePixels: Math.min(96, Math.max(48, width * 0.08))
    readonly property real pageBounceOffset: pageBouncePixels / Math.max(1, width)
    readonly property real visualPageOffset: pageOffset + pageOverscroll
    readonly property bool pageSettled: !pageBouncing && Math.abs(pageOffset - currentPage) < 0.01
    property bool pageIndicatorVisible: false
    property bool pageIndicatorHovered: false
    property string edgeHoverSide: ""
    property string edgeButtonSide: ""
    property string dragEdgeSide: ""
    property bool dragEdgeConsumed: false
    property int dragStartPage: 0
    property real dragEdgeProgress: 0
    readonly property int edgeZoneW: 24
    readonly property int edgeBtnSize: 44
    readonly property int safeBottom: Math.min(height, App.desktopSafeBottom())
    property string lastDragOverlayKey: ""

    // interaction state
    property string renamePath: ""
    property string renameInitial: ""
    property double renameCommitAt: 0
    property string lastClickPath: ""
    property double lastClickAt: 0

    // drag: mode "" | "reorder" (Alt) | "files" (default)
    property string dragPath: ""
    property string dragMode: ""
    property var dragPaths: []
    property var dragOrigins: ({})
    property real dragOffsetX: 0
    property real dragOffsetY: 0
    property real dragPressX: 0
    property real dragPressY: 0
    property real pointerX: 0
    property real pointerY: 0
    property bool dragMoved: false
    property bool draggingExternal: false
    property var previewMap: ({})
    property string fileDropTarget: ""
    property bool trashHover: false
    property bool externalTrashActive: false
    property bool externalTrashHover: false
    property string dragHintText: ""
    property string dragAction: "move"

    // §34 Alt-sort magnetic smoothing: continuous raw position + hysteretic
    // discrete target slot + smoothstep magnetic blend + spring follower.
    property real reorderRawX: 0
    property real reorderRawY: 0
    property real reorderVisX: 0
    property real reorderVisY: 0
    property real reorderVelX: 0
    property real reorderVelY: 0
    property real reorderBlendX: 0
    property real reorderBlendY: 0
    property var reorderTargetSlot: null
    property var reorderPendingSlot: null
    property double reorderPendingSince: 0
    property var reorderSettleOffsets: ({})
    property real reorderSettleT: 0

    // §35 external drag hint grace state (DropArea -> DropArea transfers)
    property double externalHintAt: 0

    // Ctrl+drag smudge selection (matches FileWindow Ctrl+drag semantics)
    property bool smudgePressed: false
    property bool smudgeActive: false
    property string smudgeAnchorPath: ""
    property var smudgeBase: []
    property bool smudgeRemove: false
    property real smudgePressX: 0
    property real smudgePressY: 0
    property var smudgeAnchorSlot: [0, 0]
    property bool smudgeSuppressClick: false

    // hover tooltip
    property string hoverPath: ""
    property real hoverX: 0
    property real hoverY: 0
    property bool hoverActive: false

    // marquee
    property bool marqueePressed: false
    property bool marqueeActive: false
    property real marqueePressX: 0
    property real marqueePressY: 0
    property real marqueeMouseX: 0
    property real marqueeMouseY: 0
    property var marqueeBase: []
    property bool marqueeAdditive: false

    // context menu
    property var menuItems: []
    property var menuBaseItems: []
    property string menuPath: ""
    property bool menuBackdrop: false
    property int menuRequestId: 0

    // dialogs
    property string pendingAction: ""
    property bool pendingDeletePermanent: false
    property var pendingDropPaths: []

    readonly property bool menuOpen: contextMenu.open || contextMenu.closing
    readonly property bool shortcutsBlocked: menuOpen || confirmDialog.open
                                                || renamePath.length > 0 || marqueePressed || marqueeActive
                                                || smudgePressed || smudgeActive
                                                || dragMoved || dragPath.length > 0
    readonly property real dragDx: pointerX - dragPressX
    readonly property real dragDy: pointerY - dragPressY
    // Bottom trash can: Android-launcher style drop zone above the taskbar.
    readonly property int trashW: 200
    readonly property int trashH: 64
    readonly property real trashX: Math.round((win.width - trashW) / 2)
    readonly property real trashY: win.height - 56 - trashH
    readonly property bool trashVisible: (dragMoved && dragMode === "files") || externalTrashActive
    readonly property bool trashHighlighted: trashHover || externalTrashHover
    readonly property string hoverTitle: {
        var it = itemFor(hoverPath)
        return it ? it.name : ""
    }
    readonly property string hoverSizeLabel: {
        var it = itemFor(hoverPath)
        if (!it)
            return ""
        if (!it.isDir)
            return formatSize(it.size)
        var m = Desktop.dirSizes ? Desktop.dirSizes[hoverPath] : null
        if (!m || m.pending)
            return "计算中…"
        if (m.isDrive)
            return formatSize(m.bytes) + " / " + formatSize(m.total)
        var txt = formatSize(m.bytes)
        if (m.truncated)
            return "≥ " + txt + "（部分）"
        return txt
    }

    // ---------------- helpers ----------------
    function itemFor(path) {
        for (var i = 0; i < items.length; ++i) {
            if (items[i].path === path)
                return items[i]
        }
        return null
    }

    function pageOf(path) {
        var p = positions[path]
        if (p && p.length >= 3)
            return p[2]
        var it = itemFor(path)
        return it && it.page !== undefined ? it.page : 0
    }

    function isOnCurrentPage(path) {
        return !pagingEnabled || pageOf(path) === currentPage
    }

    function slotFor(path) {
        if (previewMap && previewMap[path])
            return previewMap[path]
        var p = positions[path]
        return p ? p : [0, 0, 0]
    }

    function computePreview(dragP, targetSlot) {
        var c = Math.max(1, cols)
        var curPage = currentPage
        var crossPage = pagingEnabled && pageOf(dragP) !== curPage
        var occ = ({})
        for (var i = 0; i < items.length; ++i) {
            var p = items[i].path
            if (p === dragP)
                continue
            if (!isOnCurrentPage(p))
                continue
            var s = positions[p] || [items[i].col, items[i].row]
            occ[Math.max(0, s[1]) * c + Math.max(0, Math.min(c - 1, s[0]))] = p
        }
        var srcSlot = positions[dragP] || [0, 0]
        var src = crossPage ? -1
            : Math.max(0, srcSlot[1]) * c + Math.max(0, Math.min(c - 1, srcSlot[0]))
        var tgt = Math.max(0, targetSlot[1]) * c + Math.max(0, Math.min(c - 1, targetSlot[0]))
        if (!crossPage && tgt === src) {
            var same = {}
            same[dragP] = [tgt % c, Math.floor(tgt / c)]
            return same
        }
        if (occ[tgt] === undefined) {
            var only = {}
            only[dragP] = [tgt % c, Math.floor(tgt / c)]
            return only
        }
        var out = {}
        var chain = []
        if (crossPage) {
            // No vacated slot on the target page: push blockers forward.
            var s2 = tgt
            while (occ[s2] !== undefined && chain.length < 20000) {
                chain.push({ slot: s2, path: occ[s2] })
                ++s2
            }
            for (var cj = 0; cj < chain.length; ++cj) {
                var dstSlot = cj + 1 < chain.length ? chain[cj + 1].slot : s2
                out[chain[cj].path] = [dstSlot % c, Math.floor(dstSlot / c)]
            }
        } else {
            var dir = tgt > src ? 1 : -1
            for (var s = src + dir; dir > 0 ? s <= tgt : s >= tgt; s += dir) {
                if (occ[s] !== undefined)
                    chain.push({ slot: s, path: occ[s] })
            }
            var prevSlot = src
            for (var j = 0; j < chain.length; ++j) {
                out[chain[j].path] = [prevSlot % c, Math.floor(prevSlot / c)]
                prevSlot = chain[j].slot
            }
        }
        out[dragP] = [tgt % c, Math.floor(tgt / c)]
        return out
    }

    function origSlot(path) {
        var p = positions[path]
        if (p)
            return [Math.max(0, p[0]), Math.max(0, p[1])]
        var it = itemFor(path)
        return it ? [Math.max(0, it.col), Math.max(0, it.row)] : [0, 0]
    }

    function slotKey(c, r) {
        return c + "," + r
    }

    function previewSignature(m) {
        if (!m)
            return ""
        var keys = Object.keys(m)
        keys.sort()
        var s = ""
        for (var i = 0; i < keys.length; ++i)
            s += keys[i] + "=" + m[keys[i]][0] + "," + m[keys[i]][1] + ";"
        return s
    }

    function setPreviewIfChanged(next) {
        if (previewSignature(next) !== previewSignature(previewMap))
            previewMap = next
    }

    // Batch reorder (Alt + multi-select): the selected group moves as one
    // block by delta; blockers first swap into vacated group slots, then push
    // along the drag direction into the next free slot.
    function computeBlockPreview(selPaths, anchorPath, targetSlot) {
        var c = Math.max(1, cols)
        var curPage = currentPage
        var anchorOnPage = !pagingEnabled || pageOf(anchorPath) === curPage
        var sel = {}
        var list = []
        for (var i = 0; i < selPaths.length; ++i) {
            var p = selPaths[i]
            if (!itemFor(p) || sel[p])
                continue
            sel[p] = true
            list.push(p)
        }
        if (list.length === 0)
            return {}
        var anchor = origSlot(anchorPath)
        var dc = targetSlot[0] - anchor[0]
        var dr = targetSlot[1] - anchor[1]
        var minC = 1e9, maxC = -1, minR = 1e9
        for (var a = 0; a < list.length; ++a) {
            var s0 = origSlot(list[a])
            if (s0[0] < minC) minC = s0[0]
            if (s0[0] > maxC) maxC = s0[0]
            if (s0[1] < minR) minR = s0[1]
        }
        dc = Math.max(-minC, Math.min(c - 1 - maxC, dc))
        dr = Math.max(-minR, dr)
        if (dc === 0 && dr === 0) {
            var still = {}
            for (var z = 0; z < list.length; ++z)
                still[list[z]] = origSlot(list[z])
            return still
        }
        var targets = {}
        var tKeys = {}
        for (var t = 0; t < list.length; ++t) {
            var s1 = origSlot(list[t])
            var tc = s1[0] + dc
            var tr = s1[1] + dr
            if (tc < 0 || tc >= c || tr < 0)
                return {}
            var k = slotKey(tc, tr)
            if (tKeys[k])
                return {}
            tKeys[k] = true
            targets[list[t]] = [tc, tr]
        }
        // Vacated selected slots (row-major).
        var vacated = []
        if (anchorOnPage) {
            for (var v = 0; v < list.length; ++v) {
                var vs = origSlot(list[v])
                var vk = slotKey(vs[0], vs[1])
                if (!tKeys[vk])
                    vacated.push({ col: vs[0], row: vs[1], idx: vs[1] * c + vs[0] })
            }
        }
        vacated.sort(function(x, y) { return x.idx - y.idx })
        // Blockers: non-selected items sitting on selected targets (current page only).
        var blockers = []
        for (var b = 0; b < items.length; ++b) {
            var bp = items[b].path
            if (sel[bp])
                continue
            if (!isOnCurrentPage(bp))
                continue
            var bs = origSlot(bp)
            var bk = slotKey(bs[0], bs[1])
            if (tKeys[bk])
                blockers.push({ path: bp, col: bs[0], row: bs[1], idx: bs[1] * c + bs[0] })
        }
        blockers.sort(function(x, y) { return x.idx - y.idx })
        // Occupied slots after the selected group moves (target page only).
        var occupied = {}
        for (var tk in tKeys)
            occupied[tk] = true
        for (var oi = 0; oi < items.length; ++oi) {
            var op = items[oi].path
            if (sel[op])
                continue
            if (!isOnCurrentPage(op))
                continue
            var os = origSlot(op)
            occupied[slotKey(os[0], os[1])] = true
        }
        var out = {}
        for (var si = 0; si < list.length; ++si)
            out[list[si]] = [targets[list[si]][0], targets[list[si]][1]]
        var dir = 1
        if (Math.abs(dc) >= Math.abs(dr) && dc !== 0)
            dir = dc > 0 ? 1 : -1
        else if (dr !== 0)
            dir = dr > 0 ? 1 : -1
        for (var bi = 0; bi < blockers.length; ++bi) {
            var blk = blockers[bi]
            var placed = null
            if (vacated.length > 0) {
                var v0 = vacated.shift()
                placed = [v0.col, v0.row]
            } else {
                var startIdx = blk.row * c + blk.col
                for (var pass = 0; pass < 2 && !placed; ++pass) {
                    var d = pass === 0 ? dir : -dir
                    if (d < 0) {
                        for (var li = startIdx - 1; li >= 0; --li) {
                            var lc = li % c
                            var lr = Math.floor(li / c)
                            if (!occupied[slotKey(lc, lr)]) {
                                placed = [lc, lr]
                                break
                            }
                        }
                    } else {
                        for (var ri = startIdx + 1; ri < startIdx + 20000; ++ri) {
                            var rc = ri % c
                            var rr = Math.floor(ri / c)
                            if (!occupied[slotKey(rc, rr)]) {
                                placed = [rc, rr]
                                break
                            }
                        }
                    }
                }
            }
            if (!placed)
                return {}
            out[blk.path] = placed
            occupied[slotKey(placed[0], placed[1])] = true
        }
        return out
    }

    function findFolderTarget(gx, gy) {
        for (var i = 0; i < items.length; ++i) {
            var it = items[i]
            if (!it.isDir && !it.isDirShortcut)
                continue
            if (!isOnCurrentPage(it.path))
                continue
            if (dragPaths.indexOf(it.path) >= 0)
                continue
            var s = origSlot(it.path)
            var x1 = pad + s[0] * cellW
            var y1 = pad + s[1] * cellH
            if (gx >= x1 && gx <= x1 + cellW && gy >= y1 && gy <= y1 + cellH)
                return it.path
        }
        return ""
    }

    function inTrashZone(gx, gy) {
        return gx >= trashX && gx <= trashX + trashW && gy >= trashY && gy <= trashY + trashH
    }

    function dragHintFor(folderPath, overTrash, count, action) {
        if (overTrash)
            return count > 1 ? ("移入回收站（" + count + " 项）") : "移入回收站"
        var act = action || "move"
        if (folderPath.length > 0) {
            var it = itemFor(folderPath)
            var nm = it ? it.name : ""
            if (act === "copy")
                return count > 1 ? (count + " 个项目 → 复制到 " + nm) : ("复制到 " + nm)
            if (act === "link")
                return count > 1 ? (count + " 个项目 → 在 " + nm + " 创建快捷方式")
                                   : ("在 " + nm + " 创建快捷方式")
            return count > 1 ? (count + " 个项目 → 移到 " + nm) : ("移到 " + nm)
        }
        if (act === "copy")
            return count > 1 ? (count + " 个项目 → 复制到桌面") : "复制到桌面"
        if (act === "link")
            return count > 1 ? (count + " 个项目 → 在桌面创建快捷方式") : "在桌面创建快捷方式"
        return ""
    }

    function externalActionName(proposed) {
        if (proposed === Qt.CopyAction)
            return "copy"
        if (proposed === Qt.LinkAction)
            return "link"
        return "move"
    }

    function externalDragHintAction(label, action) {
        win.externalHintAt = Date.now()
        App.updateExternalDragHint(label || "", action || "move")
        externalHintTimer.restart()
    }

    function externalDragHint(label, proposed) {
        externalDragHintAction(label, externalActionName(proposed))
    }

    function externalDragHintExited() {
        externalHintTimer.restart()
    }

    function externalDragHintEnded() {
        externalHintTimer.stop()
        App.endExternalDragHint()
    }

    function updateReorderTarget(rawCx, rawCy) {
        var c = Math.max(1, cols)
        var cur = reorderTargetSlot || origSlot(dragPath)
        var candCol = Math.max(0, Math.min(c - 1, Math.floor((rawCx - pad) / cellW)))
        var candRow = Math.max(0, Math.floor((rawCy - pad) / cellH))
        if (candCol === cur[0] && candRow === cur[1]) {
            reorderPendingSlot = null
            return
        }
        var now = Date.now()
        var fx = (rawCx - (pad + cur[0] * cellW)) / cellW
        var fy = (rawCy - (pad + cur[1] * cellH)) / cellH
        var margin = 0.08
        var outside = fx < -margin || fx > 1 + margin || fy < -margin || fy > 1 + margin
        if (outside) {
            reorderTargetSlot = [candCol, candRow]
            reorderPendingSlot = null
            return
        }
        if (!reorderPendingSlot || reorderPendingSlot[0] !== candCol
                || reorderPendingSlot[1] !== candRow) {
            reorderPendingSlot = [candCol, candRow]
            reorderPendingSince = now
        } else if (now - reorderPendingSince >= 40) {
            reorderTargetSlot = [candCol, candRow]
            reorderPendingSlot = null
        }
    }

    function updateReorderBlend() {
        var tslot = reorderTargetSlot || origSlot(dragPath)
        var tx = pad + tslot[0] * cellW
        var ty = pad + tslot[1] * cellH
        var rawX = reorderRawX
        var rawY = reorderRawY
        var dx = (rawX + cellW / 2 - (tx + cellW / 2)) / cellW
        var dy = (rawY + cellH / 2 - (ty + cellH / 2)) / cellH
        var dist = Math.sqrt(dx * dx + dy * dy)
        var weight = 0
        if (dist <= 0.25) {
            weight = 1
        } else if (dist < 0.85) {
            var t = (dist - 0.25) / 0.60
            weight = 1 - (t * t * (3 - 2 * t))
        }
        reorderBlendX = rawX + (tx - rawX) * weight
        reorderBlendY = rawY + (ty - rawY) * weight
        if (App.reducedMotion) {
            reorderVisX = reorderBlendX
            reorderVisY = reorderBlendY
            reorderVelX = 0
            reorderVelY = 0
        }
    }

    function nearestSlotForPoint(gx, gy) {
        var c = Math.max(1, cols)
        var col = Math.max(0, Math.min(c - 1, Math.floor((gx - pad) / cellW)))
        var row = Math.max(0, Math.floor((gy - pad) / cellH))
        return [col, row]
    }

    function updateFileDragOverlay(folderPath, overTrash, count, act) {
        var key = overTrash ? ("delete|" + count)
            : (act + "|" + folderPath + "|" + count)
        if (key === lastDragOverlayKey)
            return
        lastDragOverlayKey = key
        if (overTrash) {
            App.updateExternalDragHint("", "delete")
        } else {
            var label = ""
            if (folderPath.length > 0) {
                var it = itemFor(folderPath)
                label = it ? it.name : ""
            }
            App.updateExternalDragHint(label, act)
        }
    }

    function refreshFileDrag(gx, gy) {
        var act = App.desktopDragActionModifier()
        dragAction = act
        trashHover = inTrashZone(gx, gy)
        fileDropTarget = trashHover ? "" : findFolderTarget(gx, gy)
        dragHintText = dragHintFor(fileDropTarget, trashHover, dragPaths.length, act)
        updateFileDragOverlay(fileDropTarget, trashHover, dragPaths.length, act)
        if (Object.keys(previewMap).length > 0)
            previewMap = ({})
    }

    function applySmudgeSelection(gx, gy) {
        var c = Math.max(1, cols)
        var cur = nearestSlotForPoint(gx, gy)
        var a = smudgeAnchorSlot
        var aIdx = Math.max(0, a[1]) * c + Math.max(0, Math.min(c - 1, a[0]))
        var cIdx = cur[1] * c + cur[0]
        var lo = Math.min(aIdx, cIdx)
        var hi = Math.max(aIdx, cIdx)
        var range = {}
        for (var i = 0; i < items.length; ++i) {
            var p = items[i].path
            if (!isOnCurrentPage(p))
                continue
            var s = origSlot(p)
            var idx = s[1] * c + s[0]
            if (idx >= lo && idx <= hi)
                range[p] = true
        }
        var out = []
        var seen = {}
        if (smudgeRemove) {
            for (var b = 0; b < smudgeBase.length; ++b) {
                var bp = smudgeBase[b]
                if (!range[bp] && !seen[bp]) {
                    seen[bp] = true
                    out.push(bp)
                }
            }
        } else {
            for (var j = 0; j < smudgeBase.length; ++j) {
                var basePath = smudgeBase[j]
                if (!seen[basePath]) {
                    seen[basePath] = true
                    out.push(basePath)
                }
            }
            for (var k = 0; k < items.length; ++k) {
                var ip = items[k].path
                if (!isOnCurrentPage(ip))
                    continue
                if (range[ip] && !seen[ip]) {
                    seen[ip] = true
                    out.push(ip)
                }
            }
        }
        Desktop.setSelectedPaths(out)
    }

    function beginBlankSmudge(gx, gy) {
        smudgePressed = true
        smudgeActive = false
        smudgeAnchorPath = ""
        smudgeBase = Desktop.selectedPaths.slice()
        smudgeRemove = false
        smudgePressX = gx
        smudgePressY = gy
        smudgeAnchorSlot = nearestSlotForPoint(gx, gy)
    }

    function cancelSmudge() {
        if (!smudgePressed && !smudgeActive)
            return
        Desktop.setSelectedPaths(smudgeBase.slice())
        smudgePressed = false
        smudgeActive = false
        dragPath = ""
    }

    function formatSize(bytes) {
        var n = Number(bytes)
        if (!isFinite(n) || n < 0)
            return ""
        if (n < 1024)
            return Math.round(n) + " B"
        var kb = n / 1024
        if (kb < 1024)
            return Math.round(kb) + " KB"
        var mb = kb / 1024
        if (mb < 1024)
            return (mb < 10 ? mb.toFixed(1) : mb.toFixed(0)) + " MB"
        var gb = mb / 1024
        if (gb < 1024)
            return (gb < 10 ? gb.toFixed(2) : gb.toFixed(1)) + " GB"
        return (gb / 1024).toFixed(2) + " TB"
    }

    function hideTooltip() {
        hoverTimer.stop()
        hoverPath = ""
        hoverActive = false
    }

    function cardHoverEntered(path, gx, gy) {
        if (dragMoved || dragPath.length > 0 || menuOpen || renamePath.length > 0)
            return
        if (hoverPath === path) {
            hoverX = gx
            hoverY = gy
            return
        }
        hoverPath = path
        hoverX = gx
        hoverY = gy
        hoverActive = false
        hoverTimer.restart()
    }

    function cardHoverMoved(path, gx, gy) {
        if (path !== hoverPath) {
            cardHoverEntered(path, gx, gy)
            return
        }
        hoverX = gx
        hoverY = gy
    }

    function cardHoverExited(path) {
        if (path !== hoverPath)
            return
        hideTooltip()
    }

    function showPageIndicator() {
        if (!pagingEnabled || pageCount <= 1)
            return
        pageIndicatorVisible = true
        pageIndicatorHideTimer.restart()
    }

    function flipPage(dir) {
        if (!pagingEnabled || dragMoved || !pageSettled || menuOpen
                || renamePath.length > 0)
            return
        var before = currentPage
        if (dir > 0)
            Desktop.nextPage()
        else
            Desktop.prevPage()
        if (currentPage !== before) {
            showPageIndicator()
        } else if ((dir > 0 && currentPage >= pageCount - 1)
                   || (dir < 0 && currentPage <= 0)) {
            bouncePage(dir)
        }
    }

    function bouncePage(dir) {
        if (!pagingEnabled || pageBouncing)
            return
        pageBounceDir = dir
        pageBouncing = true
        pageBounceAnim.restart()
    }

    function jumpToPage(index) {
        if (!pagingEnabled || dragMoved || !pageSettled)
            return
        Desktop.setCurrentPage(index)
        showPageIndicator()
    }

    function cancelDragEdge() {
        dragEdgeTimer.stop()
        dragEdgeProgressAnim.stop()
        dragEdgeSide = ""
        dragEdgeConsumed = false
        dragEdgeProgress = 0
    }

    function updateDragEdgeDwell(gx, gy) {
        if (!pagingEnabled || !dragMoved) {
            cancelDragEdge()
            return
        }
        var side = ""
        if (gx >= 0 && gx <= win.width && gy >= 0 && gy <= win.height) {
            if (gx <= edgeZoneW)
                side = "left"
            else if (gx >= win.width - edgeZoneW)
                side = "right"
        }
        if (side !== dragEdgeSide) {
            dragEdgeTimer.stop()
            dragEdgeProgressAnim.stop()
            dragEdgeSide = side
            dragEdgeConsumed = false
            dragEdgeProgress = 0
        }
        if (side.length === 0 || dragEdgeConsumed) {
            dragEdgeTimer.stop()
            dragEdgeProgressAnim.stop()
            dragEdgeProgress = 0
            return
        }
        if (!dragEdgeTimer.running) {
            dragEdgeProgress = 0
            dragEdgeTimer.restart()
            dragEdgeProgressAnim.restart()
        }
        showPageIndicator()
    }

    function finishDragEdgeDwell() {
        if (!win.pagingEnabled || !win.dragMoved || win.dragEdgeSide.length === 0)
            return
        var dir = win.dragEdgeSide === "right" ? 1 : -1
        if (!Desktop.ensureAdjacentPage(dir))
            return
        win.dragEdgeConsumed = true
        win.dragEdgeProgressAnim.stop()
        win.dragEdgeProgress = 0
        win.showPageIndicator()
        if (win.dragMode === "reorder" && !win.autoArrangeValue) {
            var c = Math.max(1, win.cols)
            var cx = win.reorderRawX + win.cellW / 2
            var cy = win.reorderRawY + win.cellH / 2
            win.reorderTargetSlot = [
                Math.max(0, Math.min(c - 1, Math.floor((cx - win.pad) / win.cellW))),
                Math.max(0, Math.floor((cy - win.pad) / win.cellH))
            ]
            var next = win.dragPaths.length > 1
                ? win.computeBlockPreview(win.dragPaths, win.dragPath, win.reorderTargetSlot)
                : win.computePreview(win.dragPath, win.reorderTargetSlot)
            win.setPreviewIfChanged(next)
            win.updateReorderBlend()
        } else if (win.dragMode === "files") {
            win.refreshFileDrag(win.pointerX, win.pointerY)
        }
    }

    function restoreDragPage() {
        if (!pagingEnabled)
            return
        if (Desktop.isTempPage())
            Desktop.cancelTemporaryPage(true)
        else if (currentPage !== dragStartPage)
            Desktop.setCurrentPage(dragStartPage)
    }

    function cancelDrag() {
        restoreDragPage()
        endDrag()
    }

    function endDrag() {
        var wasFiles = dragMode === "files"
        dragPath = ""
        dragMoved = false
        dragMode = ""
        dragPaths = []
        dragOrigins = ({})
        previewMap = ({})
        fileDropTarget = ""
        trashHover = false
        dragHintText = ""
        dragAction = "move"
        lastDragOverlayKey = ""
        if (wasFiles)
            App.endExternalDragHint()
        dragEdgeTimer.stop()
        dragEdgeSide = ""
        dragEdgeConsumed = false
        dragEdgeProgress = 0
        reorderTargetSlot = null
        reorderPendingSlot = null
        reorderVelX = 0
        reorderVelY = 0
        reorderBlendX = reorderRawX
        reorderBlendY = reorderRawY
    }

    function beginDrag(path, mods) {
        var alt = (mods & Qt.AltModifier) !== 0
        dragMode = alt ? "reorder" : "files"
        dragStartPage = currentPage
        dragEdgeSide = ""
        dragEdgeConsumed = false
        dragEdgeProgress = 0
        dragAction = alt ? "move" : App.desktopDragActionModifier()
        var paths = []
        if (Desktop.isSelected(path) && Desktop.selectedPaths.length >= 2) {
            var sel = Desktop.selectedPaths
            for (var i = 0; i < sel.length; ++i) {
                var it = itemFor(sel[i])
                if (it && !it.isRecycle)
                    paths.push(sel[i])
            }
        }
        if (paths.length === 0) {
            if (!(Desktop.selectedPaths.length === 1 && Desktop.selectedPaths[0] === path))
                Desktop.selectPath(path, false, false)
            paths.push(path)
        }
        var basePos = origSlot(path)
        dragOffsetX = dragPressX - (pad + basePos[0] * cellW)
        dragOffsetY = dragPressY - (pad + basePos[1] * cellH)
        var origins = {}
        for (var oi = 0; oi < paths.length; ++oi)
            origins[paths[oi]] = origSlot(paths[oi])
        dragOrigins = origins
        dragPaths = paths
        dragMoved = true
        previewMap = ({})
        fileDropTarget = ""
        trashHover = false
        dragHintText = ""
        var baseX = pad + basePos[0] * cellW
        var baseY = pad + basePos[1] * cellH
        reorderRawX = baseX
        reorderRawY = baseY
        reorderBlendX = baseX
        reorderBlendY = baseY
        reorderVisX = baseX
        reorderVisY = baseY
        reorderVelX = 0
        reorderVelY = 0
        reorderTargetSlot = [basePos[0], basePos[1]]
        reorderPendingSlot = null
        reorderSettleAnim.stop()
        reorderSettleOffsets = ({})
        reorderSettleT = 0
        hideTooltip()
    }

    function startSmudgeOnCard(path, gx, gy) {
        smudgePressed = true
        smudgeActive = false
        smudgeAnchorPath = path
        smudgeBase = Desktop.selectedPaths.slice()
        smudgeRemove = smudgeBase.indexOf(path) >= 0
        smudgePressX = gx
        smudgePressY = gy
        smudgeAnchorSlot = origSlot(path)
    }

    // ---------------- card interactions ----------------
    function cardPressed(path, gx, gy, mods) {
        if (renamePath.length > 0)
            commitRename()
        pointerX = gx
        pointerY = gy
        var pos = positions[path] || [0, 0]
        var cardX = pad + pos[0] * cellW
        var cardY = pad + pos[1] * cellH
        dragPath = path
        dragMoved = false
        dragMode = ""
        dragPaths = []
        dragOffsetX = gx - cardX
        dragOffsetY = gy - cardY
        dragPressX = gx
        dragPressY = gy
        previewMap = ({})
        fileDropTarget = ""
        trashHover = false
        dragHintText = ""
        dragAction = "move"
        smudgePressed = false
        smudgeActive = false
        smudgeSuppressClick = false
        if ((mods & Qt.ControlModifier) !== 0)
            startSmudgeOnCard(path, gx, gy)
        hideTooltip()
    }

    function cardMoved(path, gx, gy, mods) {
        if (dragPath !== path && !smudgePressed)
            return
        pointerX = gx
        pointerY = gy
        if (smudgePressed) {
            if (!smudgeActive) {
                if (Math.abs(gx - smudgePressX) <= 4 && Math.abs(gy - smudgePressY) <= 4)
                    return
                smudgeActive = true
            }
            applySmudgeSelection(gx, gy)
            return
        }
        if (!dragMoved) {
            if (Math.abs(gx - dragPressX) <= 5 && Math.abs(gy - dragPressY) <= 5)
                return
            // Ctrl held before the drag threshold = smudge selection instead
            // of a file/reorder drag.
            if ((mods & Qt.ControlModifier) !== 0) {
                startSmudgeOnCard(path, dragPressX, dragPressY)
                smudgeActive = true
                applySmudgeSelection(gx, gy)
                return
            }
            beginDrag(path, mods)
        }
        if (gx < 0 || gy < 0 || gx > win.width || gy > win.height) {
            var outPaths = dragPaths.slice()
            if (outPaths.length === 0)
                outPaths = [path]
            var outMode = dragMode
            var outAction = outMode === "reorder" ? "move" : App.desktopDragActionModifier()
            endDrag()
            if (outMode !== "reorder")
                restoreDragPage()
            if (outPaths.length > 0 && outMode !== "reorder") {
                draggingExternal = true
                App.startDesktopFileDrag(outPaths, outAction)
                draggingExternal = false
            }
            return
        }
        if (dragMode === "files" && App.desktopDragShouldStartNative()) {
            var nativePaths = dragPaths.slice()
            if (nativePaths.length === 0)
                nativePaths = [path]
            var nativeAction = App.desktopDragActionModifier()
            endDrag()
            restoreDragPage()
            if (nativePaths.length > 0) {
                draggingExternal = true
                App.startDesktopFileDrag(nativePaths, nativeAction)
                draggingExternal = false
            }
            return
        }
        updateDragEdgeDwell(gx, gy)
        if (dragMode === "reorder") {
            fileDropTarget = ""
            trashHover = false
            dragHintText = ""
            if (autoArrangeValue) {
                if (Object.keys(previewMap).length > 0)
                    previewMap = ({})
                return
            }
            var srcSlot = dragOrigins[path] || origSlot(path)
            var rawX = pad + srcSlot[0] * cellW + (gx - dragPressX)
            var rawY = pad + srcSlot[1] * cellH + (gy - dragPressY)
            reorderRawX = rawX
            reorderRawY = rawY
            if (!reorderTargetSlot)
                reorderTargetSlot = [srcSlot[0], srcSlot[1]]
            updateReorderTarget(rawX + cellW / 2, rawY + cellH / 2)
            var tslot = reorderTargetSlot
            var next = dragPaths.length > 1
                ? computeBlockPreview(dragPaths, path, tslot)
                : computePreview(path, tslot)
            setPreviewIfChanged(next)
            // Magnetic blend: 1:1 raw base + smoothstep weight toward slot.
            updateReorderBlend()
        } else {
            refreshFileDrag(gx, gy)
        }
    }

    function cardReleased(path, mods) {
        if (smudgePressed) {
            if (smudgeActive)
                smudgeSuppressClick = true
            smudgePressed = false
            smudgeActive = false
            dragPath = ""
            return
        }
        if (dragPath !== path)
            return
        if (!dragMoved) {
            endDrag()
            return
        }
        if (draggingExternal) {
            endDrag()
            restoreDragPage()
            return
        }
        var mode = dragMode
        var paths = dragPaths.slice()
        var preview = previewMap
        var folder = fileDropTarget
        var trash = trashHover
        var releasePage = currentPage
        var wasTemp = Desktop.isTempPage()
        if (mode === "reorder") {
            var entries = []
            if (preview && !autoArrangeValue) {
                for (var p in preview)
                    entries.push({ path: p, col: preview[p][0], row: preview[p][1],
                                   page: pagingEnabled ? releasePage : 0 })
            }
            if (pagingEnabled && entries.length === 0 && releasePage !== dragStartPage) {
                for (var dp = 0; dp < paths.length; ++dp) {
                    var ds = origSlot(paths[dp])
                    entries.push({ path: paths[dp], col: ds[0], row: ds[1], page: releasePage })
                }
            }
            // Compute release offsets from the current smooth visual position
            // to the committed slot centres before clearing the drag state.
            var offsets = {}
            if (!autoArrangeValue && !App.reducedMotion && releasePage === dragStartPage) {
                for (var pi = 0; pi < paths.length; ++pi) {
                    var pp = paths[pi]
                    var dst = (preview && preview[pp]) ? preview[pp] : origSlot(pp)
                    var targetX = pad + dst[0] * cellW
                    var targetY = pad + dst[1] * cellH
                    var curX = 0
                    var curY = 0
                    if (pp === path) {
                        curX = reorderVisX
                        curY = reorderVisY
                    } else {
                        var bs = dragOrigins[pp] || origSlot(pp)
                        curX = pad + bs[0] * cellW + dragDx + (reorderVisX - reorderRawX)
                        curY = pad + bs[1] * cellH + dragDy + (reorderVisY - reorderRawY)
                    }
                    var ox = curX - targetX
                    var oy = curY - targetY
                    if (Math.abs(ox) > 0.5 || Math.abs(oy) > 0.5)
                        offsets[pp] = [ox, oy]
                }
            }
            if (pagingEnabled)
                pageAnimEnabled = false
            if (entries.length > 0)
                Desktop.commitLayout(entries)
            if (pagingEnabled) {
                pageOffset = currentPage
                pageAnimEnabled = true
            }
            endDrag()
            if (wasTemp && Desktop.isTempPage())
                Desktop.cancelTemporaryPage(true)
            if (Object.keys(offsets).length > 0) {
                reorderSettleOffsets = offsets
                reorderSettleT = 0
                reorderSettleAnim.restart()
            }
            return
        }
        var action = App.desktopDragActionModifier()
        if ((mods & Qt.ControlModifier) !== 0)
            action = "copy"
        else if ((mods & Qt.AltModifier) !== 0)
            action = "link"
        endDrag()
        if (wasTemp && Desktop.isTempPage())
            Desktop.cancelTemporaryPage(true)
        else if (pagingEnabled && currentPage !== dragStartPage)
            Desktop.setCurrentPage(dragStartPage)
        if (trash) {
            Desktop.dropPaths(paths, "shell:RecycleBinFolder", "move")
        } else if (folder.length > 0) {
            Desktop.dropPaths(paths, folder, action)
        } else if (action === "copy" || action === "link") {
            Desktop.dropPaths(paths, "", action)
        }
    }

    function cardClicked(path, ctrl, shift, onName) {
        if (smudgeSuppressClick) {
            smudgeSuppressClick = false
            return
        }
        if (menuOpen || renamePath.length > 0)
            return
        Desktop.selectPath(path, ctrl, shift)
        if (rootItem)
            rootItem.forceActiveFocus()
    }

    function handleNameClick(path) {
        if (renamePath.length > 0)
            return
        if (menuOpen)
            return
        var now = Date.now()
        var delta = now - lastClickAt
        if (path === lastClickPath && delta > App.doubleClickInterval && delta <= 1500) {
            lastClickPath = ""
            startRename(path)
            return
        }
        lastClickPath = path
        lastClickAt = now
    }

    function cardRightClicked(path, gx, gy) {
        if (renamePath.length > 0)
            commitRename()
        hideTooltip()
        if (!Desktop.isSelected(path))
            Desktop.selectPath(path, false, false)
        showContextMenu(path, false, gx, gy)
    }

    function startRename(path) {
        var it = itemFor(path)
        if (!it || it.isRecycle)
            return
        hideTooltip()
        lastClickPath = ""
        renameInitial = it.isLnk ? it.name : (it.fileName.length > 0 ? it.fileName : it.name)
        renamePath = path
        Desktop.setWatching(false)
    }

    function commitRename(text) {
        if (renamePath.length === 0)
            return
        var path = renamePath
        renamePath = ""
        renameCommitAt = Date.now()
        Desktop.setWatching(true)
        var name = String(text || "").trim()
        if (name.length > 0 && name !== renameInitial && Desktop.isValidNewName(name))
            Desktop.requestRename(path, name)
        Qt.callLater(function() {
            if (rootItem && win.active && win.renamePath.length === 0)
                rootItem.forceActiveFocus()
        })
    }

    function cancelRename() {
        if (renamePath.length === 0)
            return
        renamePath = ""
        Desktop.setWatching(true)
        Qt.callLater(function() {
            if (rootItem && win.active && win.renamePath.length === 0)
                rootItem.forceActiveFocus()
        })
    }

    function openSelected() {
        var sel = Desktop.selectedPaths
        for (var i = 0; i < sel.length; ++i)
            Desktop.activate(sel[i])
    }

    function moveSelection(key) {
        var sel = Desktop.selectedPaths
        if (sel.length === 0)
            return false
        var cur = sel[0]
        var curSlot = positions[cur]
        if (!curSlot)
            return false
        var best = ""
        var bestScore = 1e9
        for (var i = 0; i < items.length; ++i) {
            var p = items[i].path
            if (p === cur)
                continue
            if (!isOnCurrentPage(p))
                continue
            var s = positions[p]
            if (!s)
                continue
            var dx = s[0] - curSlot[0]
            var dy = s[1] - curSlot[1]
            var ok = false
            if (key === Qt.Key_Left) ok = dy === 0 && dx < 0
            else if (key === Qt.Key_Right) ok = dy === 0 && dx > 0
            else if (key === Qt.Key_Up) ok = dx === 0 && dy < 0
            else if (key === Qt.Key_Down) ok = dx === 0 && dy > 0
            if (!ok)
                continue
            var score = Math.abs(dx) + Math.abs(dy)
            if (score < bestScore) {
                bestScore = score
                best = p
            }
        }
        if (best.length > 0) {
            Desktop.selectPath(best, false, false)
            return true
        }
        return false
    }

    // ---------------- menus ----------------
    function attachShellItems(baseItems, shellOut, loading) {
        var hasMore = false
        for (var i = 0; i < baseItems.length; ++i) {
            if (baseItems[i].id === "moreOptions" && baseItems[i].submenu)
                hasMore = true
        }
        if (!hasMore)
            return baseItems
        var out = []
        for (var m = 0; m < baseItems.length; ++m) {
            var it = baseItems[m]
            if (it.id === "moreOptions" && it.submenu) {
                var sub = []
                for (var j = 0; j < it.submenu.length; ++j)
                    sub.push(it.submenu[j])
                if (loading) {
                    sub.push({ id: "", label: "加载系统菜单…", shortcut: "", enabled: false,
                               checked: false, separator: false, submenu: [] })
                } else if (shellOut) {
                    for (var k = 0; k < shellOut.length; ++k) {
                        if (sub.length === 0 && shellOut[k].separator)
                            continue
                        sub.push(shellOut[k])
                    }
                }
                var copy = {}
                for (var key in it)
                    copy[key] = it[key]
                copy.submenu = sub
                out.push(copy)
            } else {
                out.push(it)
            }
        }
        return out
    }

    function showContextMenu(path, backdrop, x, y) {
        hideTooltip()
        menuPath = path
        menuBackdrop = backdrop
        var base = Desktop.contextMenuItems(path, backdrop)
        menuBaseItems = base
        menuRequestId = Desktop.requestShellContextItems(path, backdrop)
        if (menuRequestId > 0)
            menuItems = attachShellItems(base, null, true)
        else
            menuItems = base
        contextMenu.show(x, y)
    }

    function runMenuAction(id) {
        if (id === "shellMore" || id.indexOf("shell:") === 0) {
            Desktop.invokeShellContext(id, menuPath, menuBackdrop)
            return
        }
        if (id === "rename") {
            startRename(menuPath)
            return
        }
        if (id === "delete") {
            Desktop.deleteSelection(false)
            return
        }
        if (id === "deletePermanent") {
            requestDelete(true)
            return
        }
        if (id === "dyn") {
            App.openDynForImage(menuPath)
            return
        }
        Desktop.invokeContextMenu(id, menuPath)
    }

    // ---------------- marquee ----------------
    function applyMarqueeSelection() {
        var x1 = Math.min(marqueePressX, marqueeMouseX)
        var y1 = Math.min(marqueePressY, marqueeMouseY)
        var x2 = Math.max(marqueePressX, marqueeMouseX)
        var y2 = Math.max(marqueePressY, marqueeMouseY)
        var out = []
        if (marqueeAdditive) {
            for (var b = 0; b < marqueeBase.length; ++b)
                out.push(marqueeBase[b])
        }
        for (var i = 0; i < items.length; ++i) {
            var path = items[i].path
            if (!isOnCurrentPage(path))
                continue
            var s = positions[path] || [items[i].col, items[i].row]
            var ix1 = pad + s[0] * cellW
            var iy1 = pad + s[1] * cellH
            var ix2 = ix1 + cellW
            var iy2 = iy1 + cellH
            if (ix2 >= x1 && ix1 <= x2 && iy2 >= y1 && iy1 <= y2) {
                if (out.indexOf(path) < 0)
                    out.push(path)
            }
        }
        Desktop.setSelectedPaths(out)
    }

    // ---------------- drops / delete ----------------
    function collectDropPaths(drop) {
        var paths = []
        if (drop.source && drop.source.dragPaths && drop.source.dragPaths.length > 0) {
            for (var i = 0; i < drop.source.dragPaths.length; ++i)
                paths.push(String(drop.source.dragPaths[i]))
        } else if (drop.hasUrls) {
            for (var j = 0; j < drop.urls.length; ++j) {
                var p = Desktop.localPathFromUrl(String(drop.urls[j]))
                if (p.length > 0 && paths.indexOf(p) < 0)
                    paths.push(p)
            }
        }
        return paths
    }

    function handleDroppedPaths(paths, targetPath, action) {
        win.externalDragHintEnded()
        if (!paths || paths.length === 0)
            return
        var isRecycle = String(targetPath).toLowerCase() === "shell:recyclebinfolder"
        if (isRecycle) {
            // Round 12: the bottom trash zone / recycle drop is immediate (no
            // confirm; the recycle bin itself is a logical delete).
            Desktop.dropPaths(paths, "shell:RecycleBinFolder", "move")
            return
        }
        Desktop.dropPaths(paths, targetPath || "",
                          action === "copy" ? "copy" : (action === "link" ? "link" : "move"))
    }

    function requestDelete(permanent) {
        var sel = Desktop.selectedPaths
        var count = 0
        for (var i = 0; i < sel.length; ++i) {
            var it = itemFor(sel[i])
            if (it && !it.isRecycle)
                count++
        }
        if (count === 0)
            return
        if (permanent || Desktop.confirmDelete()) {
            pendingAction = "delete"
            pendingDeletePermanent = permanent
            confirmDialog.hasCancel = true
            confirmDialog.show(permanent ? "永久删除" : "删除到回收站",
                               permanent
                                   ? "将永久删除选中的 " + count + " 个项目，此操作不可恢复。"
                                   : "将把选中的 " + count + " 个项目移入回收站。",
                               permanent ? "永久删除" : "删除", "取消")
        } else {
            Desktop.deleteSelection(permanent)
        }
    }

    function confirmAccepted() {
        var action = pendingAction
        pendingAction = ""
        if (action === "delete")
            Desktop.deleteSelection(pendingDeletePermanent)
        else if (action === "emptyRecycle")
            Desktop.invokeContextMenu("emptyRecycle", "")
        else if (action === "dropRecycle") {
            Desktop.dropPaths(pendingDropPaths, "shell:RecycleBinFolder", "move")
            pendingDropPaths = []
        }
    }

    // ---------------- keyboard ----------------
    function handleKey(event) {
        if (confirmDialog.open)
            return false
        if (event.key === Qt.Key_Escape) {
            if (menuOpen) {
                contextMenu.close()
                return true
            }
            if (smudgePressed || smudgeActive) {
                cancelSmudge()
                return true
            }
            if (marqueePressed || marqueeActive) {
                marqueePressed = false
                marqueeActive = false
                return true
            }
            if (dragPath.length > 0) {
                cancelDrag()
                return true
            }
            if (renamePath.length > 0) {
                cancelRename()
                return true
            }
            if (Desktop.selectedPaths.length > 0)
                Desktop.clearSelection()
            return true
        }
        if (renamePath.length > 0)
            return false
        if (shortcutsBlocked)
            return false
        var ctrl = (event.modifiers & Qt.ControlModifier) !== 0
        var shift = (event.modifiers & Qt.ShiftModifier) !== 0
        if (event.key === Qt.Key_F2) {
            if (Desktop.selectedPaths.length === 1) {
                startRename(Desktop.selectedPaths[0])
                return true
            }
            return false
        }
        if (event.key === Qt.Key_Delete) {
            requestDelete(shift)
            return true
        }
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (Date.now() - renameCommitAt < 250)
                return true
            if (ctrl && shift) {
                var sel = Desktop.selectedPaths
                if (sel.length === 1)
                    Desktop.runAsAdminOnce(sel[0])
                return true
            }
            openSelected()
            return true
        }
        if (ctrl && shift && event.key === Qt.Key_C) {
            Desktop.copyPath("")
            return true
        }
        if (ctrl && event.key === Qt.Key_C) {
            Desktop.copySelection()
            return true
        }
        if (ctrl && event.key === Qt.Key_X) {
            Desktop.cutSelection()
            return true
        }
        if (ctrl && event.key === Qt.Key_V) {
            Desktop.paste()
            return true
        }
        if (ctrl && shift && event.key === Qt.Key_N) {
            Desktop.invokeContextMenu("newFolder", "")
            return true
        }
        if (ctrl && event.key === Qt.Key_Z) {
            if (typeof File !== "undefined" && File.canUndo)
                File.undoLastAction()
            return true
        }
        if (ctrl && event.key === Qt.Key_A) {
            Desktop.selectAll()
            return true
        }
        if (event.key === Qt.Key_F5) {
            Desktop.refresh()
            return true
        }
        if (event.key === Qt.Key_Left || event.key === Qt.Key_Right
                || event.key === Qt.Key_Up || event.key === Qt.Key_Down)
            return moveSelection(event.key)
        return false
    }

    Behavior on pageOffset {
        enabled: win.pagingEnabled && win.pageAnimEnabled
        NumberAnimation {
            duration: App.reducedMotion ? 1 : 380
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Expressive.curveMain
        }
    }

    SequentialAnimation {
        id: pageBounceAnim
        NumberAnimation {
            target: win
            property: "pageOverscroll"
            from: 0
            to: win.pageBounceDir * win.pageBounceOffset
            duration: App.reducedMotion ? 1 : 60
            easing.type: Easing.OutCubic
        }
        NumberAnimation {
            target: win
            property: "pageOverscroll"
            from: win.pageBounceDir * win.pageBounceOffset
            to: 0
            duration: App.reducedMotion ? 1 : 200
            easing.type: Easing.OutCubic
        }
        onFinished: {
            win.pageOverscroll = 0
            win.pageBounceDir = 0
            win.pageBouncing = false
        }
    }

    onCurrentPageChanged: {
        if (win.pageBouncing) {
            pageBounceAnim.stop()
            win.pageOverscroll = 0
            win.pageBounceDir = 0
            win.pageBouncing = false
        }
        if (!win.pagingEnabled)
            return
        win.pageOffset = win.currentPage
        win.showPageIndicator()
    }
    onPagingEnabledChanged: {
        win.edgeHoverSide = ""
        win.edgeButtonSide = ""
        win.cancelDragEdge()
        if (win.pageBouncing || win.pageOverscroll !== 0) {
            pageBounceAnim.stop()
            win.pageOverscroll = 0
            win.pageBounceDir = 0
            win.pageBouncing = false
        }
        win.pageOffset = win.pagingEnabled ? win.currentPage : 0
    }

    Timer {
        id: pageIndicatorHideTimer
        interval: 1500
        repeat: false
        onTriggered: {
            if (!win.pageIndicatorHovered)
                win.pageIndicatorVisible = false
        }
    }

    Timer {
        id: edgeShowTimer
        interval: 150
        repeat: false
        onTriggered: {
            if (win.edgeHoverSide.length > 0 && win.pagingEnabled && !win.dragMoved
                    && !win.menuOpen && win.renamePath.length === 0) {
                win.edgeButtonSide = win.edgeHoverSide
                win.showPageIndicator()
            }
        }
    }

    Timer {
        id: dragEdgeTimer
        interval: 600
        repeat: false
        onTriggered: win.finishDragEdgeDwell()
    }

    PropertyAnimation {
        id: dragEdgeProgressAnim
        target: win
        property: "dragEdgeProgress"
        from: 0
        to: 1
        duration: 600
        easing.type: Easing.Linear
    }

    Timer {
        id: dragModifierTimer
        interval: 40
        repeat: true
        running: win.dragMoved && win.dragMode === "files" && !win.draggingExternal
        onTriggered: win.refreshFileDrag(win.pointerX, win.pointerY)
    }

    // §34 spring follower for the Alt-sort magnetic visual position.
    Timer {
        id: reorderTimer
        interval: 16
        repeat: true
        running: win.dragMoved && win.dragMode === "reorder" && !win.autoArrangeValue
        onTriggered: {
            // 40ms dwell: switch the hysteretic target even when the pointer
            // stopped just past the slot boundary.
            if (win.reorderPendingSlot && win.dragPath.length > 0) {
                var curT = win.reorderTargetSlot || win.origSlot(win.dragPath)
                var pend = win.reorderPendingSlot
                if ((pend[0] !== curT[0] || pend[1] !== curT[1])
                        && Date.now() - win.reorderPendingSince >= 40) {
                    win.reorderTargetSlot = [pend[0], pend[1]]
                    win.reorderPendingSlot = null
                    var next = win.dragPaths.length > 1
                        ? win.computeBlockPreview(win.dragPaths, win.dragPath,
                                                  win.reorderTargetSlot)
                        : win.computePreview(win.dragPath, win.reorderTargetSlot)
                    win.setPreviewIfChanged(next)
                    win.updateReorderBlend()
                }
            }
            if (App.reducedMotion) {
                win.reorderVisX = win.reorderBlendX
                win.reorderVisY = win.reorderBlendY
                win.reorderVelX = 0
                win.reorderVelY = 0
                return
            }
            var k = 520
            var c = 42
            for (var i = 0; i < 2; ++i) {
                var dt = 0.008
                win.reorderVelX += (k * (win.reorderBlendX - win.reorderVisX)
                                    - c * win.reorderVelX) * dt
                win.reorderVisX += win.reorderVelX * dt
                win.reorderVelY += (k * (win.reorderBlendY - win.reorderVisY)
                                    - c * win.reorderVelY) * dt
                win.reorderVisY += win.reorderVelY * dt
            }
        }
    }

    NumberAnimation {
        id: reorderSettleAnim
        target: win
        property: "reorderSettleT"
        from: 0
        to: 1
        duration: App.reducedMotion ? 1 : 90
        easing.type: Easing.OutCubic
        onFinished: {
            win.reorderSettleOffsets = ({})
            win.reorderSettleT = 0
        }
    }

    Timer {
        id: externalHintTimer
        interval: 120
        repeat: false
        onTriggered: App.endExternalDragHint()
    }

    Timer {
        id: hoverTimer
        interval: 300
        repeat: false
        onTriggered: {
            if (win.hoverPath.length === 0 || win.dragMoved || win.dragPath.length > 0
                    || win.smudgePressed || win.smudgeActive
                    || win.menuOpen || win.renamePath.length > 0)
                return
            var it = win.itemFor(win.hoverPath)
            if (!it)
                return
            win.hoverActive = true
            if (it.isDir)
                Desktop.requestDirSize(win.hoverPath)
        }
    }

    onActiveChanged: {
        if (active && win.renamePath.length === 0 && rootItem)
            rootItem.forceActiveFocus()
    }

    Connections {
        target: Desktop
        function onShellContextItemsReady(requestId, items) {
            if (requestId !== win.menuRequestId)
                return
            if (!(contextMenu.open || contextMenu.closing))
                return
            win.menuItems = win.attachShellItems(win.menuBaseItems, items, false)
        }
        function onStartRenameRequested(path) {
            win.startRename(path)
        }
        function onItemsChanged() {
            win.lastClickPath = ""
            if (win.dragPath.length > 0 && !win.itemFor(win.dragPath))
                win.endDrag()
            if (win.dragMoved) {
                for (var i = 0; i < win.dragPaths.length; ++i) {
                    if (!win.itemFor(win.dragPaths[i])) {
                        win.endDrag()
                        break
                    }
                }
            }
            if (win.hoverPath.length > 0 && !win.itemFor(win.hoverPath))
                win.hideTooltip()
            if (win.renamePath.length > 0 && !win.itemFor(win.renamePath)) {
                win.renamePath = ""
                Desktop.setWatching(true)
            }
        }
    }

    Item {
        id: rootItem
        anchors.fill: parent
        focus: true

        Keys.onPressed: (event) => {
            if (win.handleKey(event))
                event.accepted = true
        }

        WheelHandler {
            id: pageWheel
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                if (!win.pagingEnabled || win.dragMoved || win.menuOpen)
                    return
                var meta = ((event.modifiers & Qt.MetaModifier) !== 0) || App.winKeyDown()
                if (!meta)
                    return
                var dy = event.angleDelta.y
                if (dy === 0)
                    return
                event.accepted = true
                App.markWinComboConsumed()
                win.flipPage(dy < 0 ? 1 : -1)
            }
        }

        // Blank background: marquee selection / backdrop menu / blank drop.
        MouseArea {
            id: bgMouse
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            z: 0

            onPressed: (mouse) => {
                var g = mapToItem(null, mouse.x, mouse.y)
                if (win.renamePath.length > 0)
                    win.commitRename()
                if (mouse.button === Qt.RightButton) {
                    win.showContextMenu("", true, g.x, g.y)
                    return
                }
                if ((mouse.modifiers & Qt.ControlModifier) !== 0) {
                    win.beginBlankSmudge(g.x, g.y)
                    if (rootItem)
                        rootItem.forceActiveFocus()
                    return
                }
                win.smudgePressed = false
                win.smudgeActive = false
                win.marqueePressed = true
                win.marqueeActive = false
                win.marqueePressX = g.x
                win.marqueePressY = g.y
                win.marqueeMouseX = g.x
                win.marqueeMouseY = g.y
                win.marqueeAdditive = (mouse.modifiers & Qt.ShiftModifier) !== 0
                win.marqueeBase = win.marqueeAdditive ? Desktop.selectedPaths.slice() : []
                if (rootItem)
                    rootItem.forceActiveFocus()
            }
            onPositionChanged: (mouse) => {
                if (win.smudgePressed) {
                    if (!pressed)
                        return
                    var sg = mapToItem(null, mouse.x, mouse.y)
                    if (!win.smudgeActive) {
                        if (Math.abs(sg.x - win.smudgePressX) > 4
                                || Math.abs(sg.y - win.smudgePressY) > 4)
                            win.smudgeActive = true
                        else
                            return
                    }
                    win.applySmudgeSelection(sg.x, sg.y)
                    return
                }
                if (!win.marqueePressed || !pressed)
                    return
                var g = mapToItem(null, mouse.x, mouse.y)
                win.marqueeMouseX = g.x
                win.marqueeMouseY = g.y
                if (!win.marqueeActive) {
                    if (Math.abs(g.x - win.marqueePressX) > 4
                            || Math.abs(g.y - win.marqueePressY) > 4)
                        win.marqueeActive = true
                    else
                        return
                }
                win.applyMarqueeSelection()
            }
            onReleased: {
                if (win.smudgePressed) {
                    if (!win.smudgeActive)
                        Desktop.clearSelection()
                    win.smudgePressed = false
                    win.smudgeActive = false
                    return
                }
                if (!win.marqueePressed)
                    return
                if (!win.marqueeActive) {
                    if (!win.marqueeAdditive)
                        Desktop.clearSelection()
                } else {
                    win.applyMarqueeSelection()
                }
                win.marqueePressed = false
                win.marqueeActive = false
            }
            onCanceled: {
                if (win.smudgePressed) {
                    win.cancelSmudge()
                    return
                }
                win.marqueePressed = false
                win.marqueeActive = false
            }
        }

        // Blank-area drop target (desktop folder).
        DropArea {
            anchors.fill: parent
            z: 0
            onEntered: (drag) => win.externalDragHint("桌面", drag.proposedAction)
            onPositionChanged: (drag) => win.externalDragHint("桌面", drag.proposedAction)
            onExited: win.externalDragHintExited()
            onDropped: (drop) => {
                win.externalDragHintEnded()
                var paths = win.collectDropPaths(drop)
                if (paths.length === 0)
                    return
                var action = drop.proposedAction === Qt.CopyAction
                    ? "copy"
                    : (drop.proposedAction === Qt.LinkAction ? "link" : "move")
                drop.acceptProposedAction()
                win.handleDroppedPaths(paths, "", action)
            }
        }

        Repeater {
            model: win.items
            delegate: DesktopIconCard {
                id: card
                readonly property string itemPath: modelData.path
                readonly property var slot: win.slotFor(itemPath)
                readonly property bool isDragCard: win.dragMoved
                    && win.dragPaths.indexOf(itemPath) >= 0
                readonly property bool isReorderDragged: win.dragMoved
                    && win.dragMode === "reorder"
                    && win.dragPaths.indexOf(itemPath) >= 0
                readonly property var baseSlot: win.dragOrigins[itemPath]
                    ? win.dragOrigins[itemPath] : win.origSlot(itemPath)
                readonly property int itemPage: win.pageOf(itemPath)
                readonly property bool settling: win.reorderSettleOffsets
                    && win.reorderSettleOffsets[itemPath] !== undefined
                readonly property var settleOff: settling ? win.reorderSettleOffsets[itemPath]
                                                          : [0, 0]
                readonly property real smoothDeltaX: win.reorderVisX - win.reorderRawX
                readonly property real smoothDeltaY: win.reorderVisY - win.reorderRawY
                visible: Math.abs(itemPage - win.pageOffset) <= 1.5 || isDragCard
                enabled: win.pageSettled || isDragCard
                x: isReorderDragged
                    ? (itemPath === win.dragPath
                       ? win.reorderVisX
                       : win.pad + baseSlot[0] * win.cellW + win.dragDx + smoothDeltaX)
                    : (isDragCard
                       ? win.pad + baseSlot[0] * win.cellW + win.dragDx
                       : (settling
                          ? win.pad + slot[0] * win.cellW
                            + settleOff[0] * (1 - win.reorderSettleT)
                            + (itemPage - win.visualPageOffset) * win.width
                          : win.pad + slot[0] * win.cellW
                            + (itemPage - win.visualPageOffset) * win.width))
                y: isReorderDragged
                    ? (itemPath === win.dragPath
                       ? win.reorderVisY
                       : win.pad + baseSlot[1] * win.cellH + win.dragDy + smoothDeltaY)
                    : (isDragCard
                       ? win.pad + baseSlot[1] * win.cellH + win.dragDy
                       : (settling
                          ? win.pad + slot[1] * win.cellH
                            + settleOff[1] * (1 - win.reorderSettleT)
                          : win.pad + slot[1] * win.cellH))
                z: (isDragCard || settling) ? 30 : 1

                name: modelData.name
                path: itemPath
                fileName: modelData.fileName || ""
                iconKind: modelData.iconKind && modelData.iconKind.length > 0
                    ? modelData.iconKind : "file"
                iconKey: Desktop.iconKeys && Desktop.iconKeys[itemPath]
                    ? String(Desktop.iconKeys[itemPath]) : ""
                isDir: modelData.isDir
                isDirShortcut: modelData.isDirShortcut === true
                isLnk: modelData.isLnk === true
                       || String(modelData.extension || "").toLowerCase() === "lnk"
                isRecycle: modelData.isRecycle
                selected: win.selectedPaths.indexOf(itemPath) >= 0
                cut: win.cutPaths && win.cutPaths.indexOf(itemPath) >= 0
                renaming: win.renamePath === itemPath
                initialEditText: win.renameInitial
                dragging: isDragCard
                dragActive: win.dragPath.length > 0
                dropHighlight: win.dragMode === "files" && win.fileDropTarget === itemPath

                Behavior on x {
                    enabled: win.dragMoved && win.dragMode === "reorder"
                             && win.dragPaths.indexOf(itemPath) < 0 && win.pageSettled
                    NumberAnimation {
                        duration: App.reducedMotion ? 1 : 180
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.04
                    }
                }
                Behavior on y {
                    enabled: win.dragMoved && win.dragMode === "reorder"
                             && win.dragPaths.indexOf(itemPath) < 0 && win.pageSettled
                    NumberAnimation {
                        duration: App.reducedMotion ? 1 : 180
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.04
                    }
                }

                onPressedAt: (gx, gy, mods) => win.cardPressed(itemPath, gx, gy, mods)
                onMovedTo: (gx, gy, mods) => win.cardMoved(itemPath, gx, gy, mods)
                onReleasedAt: (mods) => win.cardReleased(itemPath, mods)
                onHoverEntered: (gx, gy) => win.cardHoverEntered(itemPath, gx, gy)
                onHoverMoved: (gx, gy) => win.cardHoverMoved(itemPath, gx, gy)
                onHoverExited: () => win.cardHoverExited(itemPath)
                onClicked: (ctrl, shift, onName) => win.cardClicked(itemPath, ctrl, shift, onName)
                onNameClicked: (ctrl, shift) => win.handleNameClick(itemPath)
                onDoubleClicked: (ctrl, shift) => {
                    win.lastClickPath = ""
                    Desktop.activate(itemPath)
                }
                onRightClicked: (gx, gy) => win.cardRightClicked(itemPath, gx, gy)
                onRenameCommitted: (text) => win.commitRename(text)
                onRenameCancelled: win.cancelRename()
                onDragHover: (proposed) => win.externalDragHint(modelData.name, proposed)
                onDragExited: win.externalDragHintExited()
                onDroppedPaths: (paths, action) => win.handleDroppedPaths(paths, itemPath, action)
            }
        }

        Rectangle {
            visible: win.marqueeActive
            z: 25
            x: Math.min(win.marqueePressX, win.marqueeMouseX)
            y: Math.min(win.marqueePressY, win.marqueeMouseY)
            width: Math.abs(win.marqueeMouseX - win.marqueePressX)
            height: Math.abs(win.marqueeMouseY - win.marqueePressY)
            radius: 4
            color: Expressive.withAlpha(App.accentColor, 0.14)
            border.width: 1.5
            border.color: App.accentColor
        }

        // Paging (experimental): edge hover hot zones reveal flip buttons.
        MouseArea {
            id: leftEdgeHot
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: win.edgeZoneW
            height: Math.min(win.height, 640)
            z: 90
            hoverEnabled: true
            visible: win.pagingEnabled && !win.dragMoved && !win.menuOpen
                     && win.renamePath.length === 0 && win.pageSettled
            enabled: visible && win.currentPage > 0
            onEntered: {
                win.edgeHoverSide = "left"
                edgeShowTimer.restart()
            }
            onExited: {
                if (win.edgeHoverSide === "left")
                    win.edgeHoverSide = ""
                if (win.edgeButtonSide === "left")
                    win.edgeButtonSide = ""
                edgeShowTimer.stop()
            }
            onClicked: win.flipPage(-1)
        }

        MouseArea {
            id: rightEdgeHot
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: win.edgeZoneW
            height: Math.min(win.height, 640)
            z: 90
            hoverEnabled: true
            visible: win.pagingEnabled && !win.dragMoved && !win.menuOpen
                     && win.renamePath.length === 0 && win.pageSettled
            enabled: visible && win.currentPage + 1 < win.pageCount
            onEntered: {
                win.edgeHoverSide = "right"
                edgeShowTimer.restart()
            }
            onExited: {
                if (win.edgeHoverSide === "right")
                    win.edgeHoverSide = ""
                if (win.edgeButtonSide === "right")
                    win.edgeButtonSide = ""
                edgeShowTimer.stop()
            }
            onClicked: win.flipPage(1)
        }

        // Edge flip buttons (M3 glass circles).
        Rectangle {
            id: leftEdgeBtn
            z: 95
            width: win.edgeBtnSize
            height: win.edgeBtnSize
            radius: width / 2
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder
            x: win.edgeButtonSide === "left" ? 6 : -win.edgeBtnSize - 4
            y: Math.round((win.height - height) / 2)
            opacity: win.edgeButtonSide === "left" && win.pagingEnabled && !win.dragMoved ? 1 : 0
            visible: opacity > 0.01
            Behavior on opacity {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 120
                    easing.type: Easing.OutCubic
                }
            }
            Behavior on x {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 160
                    easing.type: Easing.OutCubic
                }
            }
            Text {
                anchors.centerIn: parent
                text: "‹"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 28
                font.weight: 600
            }
            MouseArea {
                anchors.fill: parent
                onClicked: {
                    win.edgeButtonSide = ""
                    win.flipPage(-1)
                }
            }
        }

        Rectangle {
            id: rightEdgeBtn
            z: 95
            width: win.edgeBtnSize
            height: win.edgeBtnSize
            radius: width / 2
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder
            x: win.edgeButtonSide === "right" ? win.width - width - 6
                                            : win.width + 4
            y: Math.round((win.height - height) / 2)
            opacity: win.edgeButtonSide === "right" && win.pagingEnabled && !win.dragMoved ? 1 : 0
            visible: opacity > 0.01
            Behavior on opacity {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 120
                    easing.type: Easing.OutCubic
                }
            }
            Behavior on x {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 160
                    easing.type: Easing.OutCubic
                }
            }
            Text {
                anchors.centerIn: parent
                text: "›"
                color: Expressive.content
                font.family: Expressive.fontFamily
                font.pixelSize: 28
                font.weight: 600
            }
            MouseArea {
                anchors.fill: parent
                onClicked: {
                    win.edgeButtonSide = ""
                    win.flipPage(1)
                }
            }
        }

        // Cross-page drag dwell feedback (progress bar at the active edge).
        Rectangle {
            visible: win.pagingEnabled && win.dragMoved && win.dragEdgeSide.length > 0
                     && win.dragEdgeProgress > 0.01
            z: 96
            width: 4
            height: Math.max(4, 240 * win.dragEdgeProgress)
            radius: 2
            color: App.accentColor
            x: win.dragEdgeSide === "left" ? 2 : win.width - width - 2
            y: Math.round((win.height - height) / 2)
        }

        // Transient page indicator capsule (dots; appears on page interaction).
        Rectangle {
            id: pageDots
            z: 100
            visible: win.pagingEnabled && win.pageCount > 1
                     && (win.pageIndicatorVisible || opacity > 0.01)
            opacity: win.pageIndicatorVisible ? 1 : 0
            width: dotsRow.implicitWidth + 20
            height: 28
            radius: 14
            color: Expressive.glassRegularBg
            border.width: 1
            border.color: Expressive.glassBorder
            x: Math.round((win.width - width) / 2)
            y: win.trashVisible ? (win.trashY - 12 - height)
                                : (win.height - 56 - height)
            Behavior on opacity {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 150
                    easing.type: Easing.OutCubic
                }
            }
            Behavior on y {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 150
                    easing.type: Easing.OutCubic
                }
            }
            MouseArea {
                anchors.fill: parent
                hoverEnabled: true
                onEntered: {
                    win.pageIndicatorHovered = true
                    pageIndicatorHideTimer.stop()
                }
                onExited: {
                    win.pageIndicatorHovered = false
                    pageIndicatorHideTimer.restart()
                }
            }
            Row {
                id: dotsRow
                anchors.centerIn: parent
                spacing: 6
                Repeater {
                    model: win.pageCount
                    delegate: Item {
                        width: 18
                        height: 18
                        Rectangle {
                            anchors.centerIn: parent
                            width: index === win.currentPage ? 18 : 6
                            height: 6
                            radius: 3
                            color: index === win.currentPage
                                ? App.accentColor
                                : Expressive.withAlpha(Expressive.content, 0.45)
                            Behavior on width {
                                NumberAnimation {
                                    duration: App.reducedMotion ? 1 : 150
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: win.jumpToPage(index)
                        }
                    }
                }
            }
        }

        // Bottom trash can (Android-launcher style): appears for file drags and
        // external OLE drops; dropping here moves straight to the recycle bin.
        Item {
            id: trashVisual
            visible: win.trashVisible
            z: 60
            x: win.trashX
            y: win.trashY
            width: win.trashW
            height: win.trashH
            opacity: visible ? 1 : 0

            Behavior on opacity {
                NumberAnimation {
                    duration: App.reducedMotion ? 1 : 140
                    easing.type: Easing.OutCubic
                }
            }

            Rectangle {
                anchors.fill: parent
                anchors.bottomMargin: 0
                radius: height / 2
                color: win.trashHighlighted
                    ? Expressive.withAlpha(Expressive.error, 0.24)
                    : Expressive.withAlpha(Expressive.surfaceContainerHigh, 0.86)
                border.width: win.trashHighlighted ? 2 : 1
                border.color: win.trashHighlighted
                    ? Expressive.error
                    : Expressive.withAlpha(Expressive.outlineVariant, 0.6)
                scale: win.trashHighlighted ? 1.06 : 1.0

                Behavior on scale {
                    NumberAnimation {
                        duration: App.reducedMotion ? 1 : 120
                        easing.type: Easing.OutBack
                        easing.overshoot: 1.04
                    }
                }
                Behavior on color {
                    ColorAnimation {
                        duration: App.reducedMotion ? 1 : Expressive.motionExpressiveFastEffects
                    }
                }

                FileGlyph {
                    anchors.centerIn: parent
                    width: 28
                    height: 28
                    kind: "recycle"
                }
            }
        }

        // External OLE drop target for the bottom trash zone.
        DropArea {
            id: trashDrop
            z: 70
            x: win.trashX - 20
            y: win.trashY - 12
            width: win.trashW + 40
            height: win.trashH + 24

            onEntered: (drag) => {
                win.externalTrashActive = true
                win.externalTrashHover = true
                win.externalDragHintAction("", "delete")
            }
            onPositionChanged: (drag) => {
                win.externalDragHintAction("", "delete")
            }
            onExited: {
                win.externalTrashActive = false
                win.externalTrashHover = false
                win.externalDragHintExited()
            }
            onDropped: (drop) => {
                win.externalDragHintEnded()
                var paths = win.collectDropPaths(drop)
                win.externalTrashActive = false
                win.externalTrashHover = false
                if (paths.length === 0)
                    return
                drop.acceptProposedAction()
                Desktop.dropPaths(paths, "shell:RecycleBinFolder", "move")
            }
        }

        // Hover tooltip: full name + size (directories compute asynchronously).
        TextMetrics {
            id: tipTitleMetrics
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.bodyMedium.size
            font.weight: 500
            text: win.hoverTitle
        }
        TextMetrics {
            id: tipSizeMetrics
            font.family: Expressive.fontFamily
            font.pixelSize: Expressive.type.caption.size
            text: win.hoverSizeLabel
        }

        Rectangle {
            id: hoverTip
            visible: win.hoverActive && win.hoverTitle.length > 0
                     && !win.dragMoved && !win.menuOpen && win.renamePath.length === 0
            z: 800
            width: Math.ceil(Math.min(300, Math.max(112,
                       Math.max(tipTitleMetrics.advanceWidth, tipSizeMetrics.advanceWidth) + 24)))
            height: tipCol.implicitHeight + 20
            radius: Expressive.shapeMd
            color: Expressive.surfaceContainerHigh
            border.width: 1
            border.color: Expressive.withAlpha(Expressive.outlineVariant, 0.6)
            x: (win.hoverX + 16 + width > win.width - 8)
                ? Math.max(8, win.hoverX - width - 16)
                : Math.max(8, Math.min(win.hoverX + 16, win.width - width - 8))
            y: (win.hoverY + 20 + height > win.height - 8)
                ? Math.max(8, win.hoverY - height - 20)
                : Math.max(8, Math.min(win.hoverY + 20, win.height - height - 8))

            Column {
                id: tipCol
                x: 12
                y: 10
                width: hoverTip.width - 24
                spacing: 4

                Text {
                    width: parent.width
                    text: win.hoverTitle
                    wrapMode: Text.Wrap
                    color: Expressive.content
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.bodyMedium.size
                    font.weight: 500
                }

                Text {
                    width: parent.width
                    text: win.hoverSizeLabel
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    color: Expressive.contentVariant
                    font.family: Expressive.fontFamily
                    font.pixelSize: Expressive.type.caption.size
                }
            }
        }

    }

    // ---------------- context menu overlay ----------------
    Item {
        id: contextOverlay
        anchors.fill: parent
        z: 900
        visible: contextMenu.open || contextMenu.closing

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
            onPressed: (mouse) => {
                contextMenu.close()
                mouse.accepted = true
            }
        }

        FileMenu {
            id: contextMenu
            items: win.menuItems
            bottomInset: Math.max(0, win.height - win.safeBottom)
            onTriggered: (id) => win.runMenuAction(id)
        }
    }

    Dialog {
        id: confirmDialog
        anchors.fill: parent
        z: 1000
        onAccepted: win.confirmAccepted()
        onCancelled: win.pendingAction = ""
    }

    Component.onCompleted: {
        win.pageOffset = win.pagingEnabled ? win.currentPage : 0
        if (rootItem)
            rootItem.forceActiveFocus()
    }
}
