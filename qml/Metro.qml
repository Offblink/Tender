// AUTO-GENERATED FILE — do not edit by hand.
// Source: Metro.css/shared/tokens.css
// Regenerate: python tools/gen_metro_qml.py
pragma Singleton
import QtQuick

QtObject {
    readonly property var accent: ({
        "amber": "#FFB900",
        "brown": "#825A2C",
        "cobalt": "#0050EF",
        "crimson": "#A20025",
        "cyan": "#1BA1E2",
        "emerald": "#008A00",
        "green": "#60A917",
        "indigo": "#6A00FF",
        "lime": "#A4C400",
        "magenta": "#D80073",
        "mauve": "#76608A",
        "olive": "#6D8764",
        "orange": "#FA6800",
        "pink": "#F472D0",
        "purple": "#7A3B7E",
        "red": "#E51400",
        "sienna": "#A0522D",
        "steel": "#647687",
        "teal": "#00ABA9",
        "violet": "#AA00FF",
    })
    readonly property var onAccent: ({
        "amber": "#000000",
        "brown": "#FFFFFF",
        "cobalt": "#FFFFFF",
        "crimson": "#FFFFFF",
        "cyan": "#000000",
        "emerald": "#FFFFFF",
        "green": "#FFFFFF",
        "indigo": "#FFFFFF",
        "lime": "#000000",
        "magenta": "#FFFFFF",
        "mauve": "#FFFFFF",
        "olive": "#FFFFFF",
        "orange": "#FFFFFF",
        "pink": "#FFFFFF",
        "purple": "#FFFFFF",
        "red": "#FFFFFF",
        "sienna": "#FFFFFF",
        "steel": "#FFFFFF",
        "teal": "#000000",
        "violet": "#FFFFFF",
    })

    readonly property color ink: "#000000"
    readonly property color paper: "#FFFFFF"
    readonly property color chrome: "#1F1F1F"
    readonly property color chrome2: "#2B2B2B"
    readonly property color line: "#D6D6D6"
    readonly property color muted: "#6E6E6E"
    readonly property color hover: "#0F000000"
    readonly property color press: "#1F000000"
    readonly property color scrim: "#8C000000"

    readonly property var type: ({
        "display": {"size": 56, "lineHeight": 64, "weight": 200, "letterSpacing": -0.67},
        "title": {"size": 34, "lineHeight": 40, "weight": 300, "letterSpacing": -0.27},
        "subtitle": {"size": 24, "lineHeight": 30, "weight": 300, "letterSpacing": 0.0},
        "body": {"size": 15, "lineHeight": 20, "weight": 400, "letterSpacing": 0.0},
        "caption": {"size": 12, "lineHeight": 16, "weight": 400, "letterSpacing": 0.0},
    })
    readonly property var grid: {
                "unit": 20,
                "gutter": 12,
                "tile": 120,
                "tileWide": 252,
                "tileLarge": 252,
                "margin": 24
        }
    readonly property var motion: {
                "quick": 167,
                "fast": 250,
                "normal": 350,
                "slow": 500,
                "flip": 600
        }

    readonly property var curveMain: [0.1, 0.9, 0.2, 1.0]
    readonly property var curveOut: [0.0, 0.0, 0.2, 1.0]
    readonly property var curveIn: [0.4, 0.0, 1.0, 1.0]

    readonly property string fontFamily: "Segoe UI"
    readonly property string fontFamilyLight: "Segoe UI Light"

    function accentColor(name) {
        return accent[name] !== undefined ? accent[name] : accent["cobalt"]
    }
    function onAccentColor(name) {
        return onAccent[name] !== undefined ? onAccent[name] : "#FFFFFF"
    }
}
