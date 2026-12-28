import QtQuick
import Tender

// Truncating path breadcrumb. Clicking a segment emits navigate(path).
Item {
    id: bc
    property string path: ""
    property var segments: []
    property var shown: []
    property bool truncated: false
    signal navigate(string path)

    function buildSegments(p) {
        var out = []
        if (!p)
            return out
        var s = p.replace(/\//g, "\\")
        var start = 0
        var acc = ""
        if (/^[A-Za-z]:/.test(s)) {
            acc = s.substring(0, 2) + "\\"
            out.push({ label: s.substring(0, 2), path: acc })
            start = 3
        }
        var parts = s.substring(start).split("\\")
        for (var i = 0; i < parts.length; ++i) {
            if (!parts[i])
                continue
            if (acc.length > 0 && acc.charAt(acc.length - 1) !== "\\")
                acc += "\\"
            acc += parts[i]
            out.push({ label: parts[i], path: acc })
        }
        return out
    }

    function textWidth(t) {
        measure.text = t
        return measure.advanceWidth
    }

    function recompute() {
        var segs = buildSegments(path)
        segments = segs
        if (segs.length === 0) {
            shown = []
            truncated = false
            return
        }
        var avail = Math.max(0, width - 6)
        var total = 0
        for (var i = 0; i < segs.length; ++i)
            total += textWidth(segs[i].label) + 26
        if (total <= avail) {
            shown = segs
            truncated = false
            return
        }
        var out = []
        var used = textWidth("…") + 30
        for (var j = segs.length - 1; j >= 0; --j) {
            var w = textWidth(segs[j].label) + 26
            if (used + w > avail && out.length > 0)
                break
            out.unshift(segs[j])
            used += w
        }
        shown = out
        truncated = out.length < segs.length
    }

    onPathChanged: recompute()
    onWidthChanged: recompute()

    TextMetrics {
        id: measure
        font.family: Expressive.fontFamily
        font.pixelSize: Expressive.type.bodyMedium.size
    }

    Row {
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        spacing: 2

        Rectangle {
            visible: bc.truncated
            width: 26
            height: 28
            radius: Expressive.shapeMd
            color: "transparent"
            TenderText {
                anchors.centerIn: parent
                text: "…"
                role: "bodyMedium"
                color: Expressive.contentVariant
            }
        }

        Repeater {
            model: bc.shown
            delegate: Row {
                spacing: 2

                Rectangle {
                    height: 28
                    width: segLabel.implicitWidth + 16
                    radius: Expressive.shapeMd
                    color: segMouse.containsMouse ? Expressive.hover : "transparent"

                    TenderText {
                        id: segLabel
                        anchors.centerIn: parent
                        text: modelData.label
                        role: "bodyMedium"
                        color: index === bc.shown.length - 1 ? Expressive.content : Expressive.contentVariant
                        font.weight: index === bc.shown.length - 1 ? 600 : 400
                    }
                    MouseArea {
                        id: segMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: bc.navigate(modelData.path)
                    }
                }
                TenderText {
                    visible: index < bc.shown.length - 1
                    anchors.verticalCenter: parent.verticalCenter
                    text: "›"
                    role: "bodyMedium"
                    color: Expressive.contentVariant
                }
            }
        }
    }
}
