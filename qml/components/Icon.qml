import QtQuick
import Tender

// Unified icon facade over Tender's hand-drawn glyph families.
//   Icon { name: "wifi"; size: 20; tone: "accent" }       // TenderGlyph
//   Icon { name: "folder"; size: 18 }                     // FileGlyph
//   Icon { name: "play"; size: 20 }                       // FeelIcon
//   Icon { name: "\uE718"; size: 14 }                     // Segoe MDL2 font glyph
// `family` defaults to "auto" which resolves the name by family kind lists;
// override with "tender" | "file" | "feel" | "font".
Item {
    id: root
    property string name: ""
    property string family: "auto"
    property int size: 20
    property color color: "transparent"
    property string tone: "regular" // regular | muted | accent | error
    property bool hovered: false
    property bool active: false
    property bool selected: false
    property real level: 0
    property bool muted: false
    property bool wifiConnected: false

    readonly property color effectiveColor: color.a > 0 ? color
        : tone === "muted" ? Expressive.contentVariant
        : tone === "accent" ? TenderTheme.accentColor
        : tone === "error" ? Expressive.error
        : Expressive.content

    readonly property var tenderKinds: ["battery", "brightness", "charging", "check", "face",
        "fingerprint", "help", "volume", "websearch", "wifi", "win"]
    readonly property var fileKinds: ["folder", "archive", "audio", "code", "doc", "drive", "exe",
        "feel", "file", "image", "lnk", "pdf", "recycle", "tender", "text", "transfer", "video"]
    readonly property var feelKinds: ["bookmark", "check", "close", "delete", "favorite",
        "favoriteFilled", "folder", "fullscreen", "fullscreenExit", "grid", "move", "muted",
        "next", "openFile", "openFolder", "pause", "play", "playlist", "prev", "refresh",
        "rename", "rotateLeft", "rotateRight", "select", "sort", "volume", "zoomIn", "zoomOut",
        "zoomReset"]

    readonly property string resolvedFamily: {
        if (family !== "auto")
            return family
        if (tenderKinds.indexOf(name) >= 0)
            return "tender"
        if (feelKinds.indexOf(name) >= 0)
            return "feel"
        if (fileKinds.indexOf(name) >= 0)
            return "file"
        return "font"
    }

    implicitWidth: size
    implicitHeight: size

    Loader {
        anchors.fill: parent
        sourceComponent: root.resolvedFamily === "tender" ? tenderGlyph
            : root.resolvedFamily === "file" ? fileGlyph
            : root.resolvedFamily === "feel" ? feelGlyph
            : fontGlyph
    }

    Component {
        id: tenderGlyph
        TenderGlyph {
            kind: root.name
            color: root.effectiveColor
            hovered: root.hovered
            active: root.active
            selected: root.selected
            level: root.level
            muted: root.muted
            wifiConnected: root.wifiConnected
        }
    }

    Component {
        id: fileGlyph
        FileGlyph {
            kind: root.name.length > 0 ? root.name : "file"
            width: root.size
            height: root.size
            contentColor: root.effectiveColor
            variantColor: root.effectiveColor
        }
    }

    Component {
        id: feelGlyph
        FeelIcon {
            kind: root.name
            width: root.size
            height: root.size
            color: root.effectiveColor
        }
    }

    Component {
        id: fontGlyph
        Text {
            anchors.centerIn: parent
            text: root.name
            color: root.effectiveColor
            font.family: "Segoe MDL2 Assets"
            font.pixelSize: root.size
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
    }
}
