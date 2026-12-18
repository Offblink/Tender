// Tender design tokens — M3 Expressive (springs, shapes, radii, glass).
// Values follow Mobile-Design's M3 Expressive tokens:
//   shared/tokens.css (shape scale, spring durations, type scale, color roles)
//   shared/glass.css  (glass recipe: dim 35%, regular bg, border/hairline)
// `dark` is driven by ShellController (theme.mode: system / light / dark);
// every role below is bound to it so all windows switch live.
pragma Singleton
import QtQuick

QtObject {
    property bool dark: true

    // ---------- M3 Expressive shape scale (dp) ----------
    readonly property int shapeNone: 0
    readonly property int shapeXs: 4
    readonly property int shapeSm: 8
    readonly property int shapeMd: 12
    readonly property int shapeLg: 16
    readonly property int shapeLgInc: 20
    readonly property int shapeXl: 28
    readonly property int shapeXlInc: 32
    readonly property int shapeXxl: 48
    readonly property int shapeFull: 9999

    // ---------- M3 color roles (theme-aware) ----------
    readonly property color surface: dark ? "#141218" : "#FEF7FF"
    readonly property color surfaceContainerLowest: dark ? "#0F0D13" : "#FFFFFF"
    readonly property color surfaceContainerLow: dark ? "#1D1B20" : "#F7F2FA"
    readonly property color surfaceContainer: dark ? "#211F26" : "#F3EDF7"
    readonly property color surfaceContainerHigh: dark ? "#2B2930" : "#ECE6F0"
    readonly property color surfaceContainerHighest: dark ? "#36343B" : "#E6E0E9"
    readonly property color content: dark ? "#E6E0E9" : "#1D1B20"
    readonly property color contentVariant: dark ? "#CAC4D0" : "#49454F"
    readonly property color outline: dark ? "#938F99" : "#79747E"
    readonly property color outlineVariant: dark ? "#49454F" : "#CAC4D0"
    readonly property color primary: dark ? "#D0BCFF" : "#6750A4"
    readonly property color contentPrimary: dark ? "#381E72" : "#FFFFFF"
    readonly property color primaryContainer: dark ? "#4F378B" : "#EADDFF"
    readonly property color contentPrimaryContainer: dark ? "#EADDFF" : "#21005D"
    readonly property color secondaryContainer: dark ? "#4A4458" : "#E8DEF8"
    readonly property color contentSecondaryContainer: dark ? "#E8DEF8" : "#1D192B"
    readonly property color tertiaryContainer: dark ? "#633B48" : "#FFD8E4"
    readonly property color contentTertiaryContainer: dark ? "#FFD8E4" : "#31111D"
    readonly property color error: dark ? "#F2B8B5" : "#B3261E"
    readonly property color contentError: dark ? "#601410" : "#FFFFFF"

    // Compatibility aliases used by existing pages/components (kept dynamic).
    readonly property color surfaceLight: surface
    readonly property color surfaceContainerLowLight: surfaceContainerLow
    readonly property color surfaceContainerHighLight: surfaceContainerHigh
    readonly property color contentLight: content
    readonly property color contentVariantLight: contentVariant
    readonly property color outlineLight: outline
    readonly property color outlineVariantLight: outlineVariant
    readonly property color primaryLight: primary
    readonly property color contentPrimaryLight: contentPrimary
    readonly property color primaryContainerLight: primaryContainer
    readonly property color contentPrimaryContainerLight: contentPrimaryContainer

    // ---------- M3 Expressive springs / motion durations (ms) ----------
    readonly property int motionExpressiveFastSpatial: 350
    readonly property int motionExpressiveDefaultSpatial: 500
    readonly property int motionExpressiveSlowSpatial: 650
    readonly property int motionExpressiveFastEffects: 150
    readonly property int motionExpressiveDefaultEffects: 200
    readonly property int motionExpressiveSlowEffects: 300
    readonly property real springOvershoot: 1.12

    readonly property var motion: ({
        "quick": motionExpressiveFastEffects,
        "fast": motionExpressiveFastSpatial,
        "normal": motionExpressiveDefaultSpatial,
        "slow": motionExpressiveSlowSpatial,
        "flip": motionExpressiveDefaultSpatial
    })
    readonly property var curveMain: [0.2, 0.0, 0.0, 1.0]
    readonly property var curveOut: [0.0, 0.0, 0.2, 1.0]
    readonly property var curveIn: [0.4, 0.0, 1.0, 1.0]

    // ---------- M3 Expressive type scale ----------
    readonly property var type: ({
        "display": {"size": 57, "lineHeight": 64, "weight": 400, "letterSpacing": 0.0},
        "headline": {"size": 32, "lineHeight": 40, "weight": 400, "letterSpacing": 0.0},
        "title": {"size": 28, "lineHeight": 36, "weight": 400, "letterSpacing": 0.0},
        "titleMedium": {"size": 16, "lineHeight": 24, "weight": 500, "letterSpacing": 0.2},
        "subtitle": {"size": 22, "lineHeight": 28, "weight": 500, "letterSpacing": 0.0},
        "body": {"size": 16, "lineHeight": 24, "weight": 400, "letterSpacing": 0.2},
        "bodyMedium": {"size": 14, "lineHeight": 20, "weight": 400, "letterSpacing": 0.2},
        "caption": {"size": 12, "lineHeight": 16, "weight": 500, "letterSpacing": 0.4},
        "labelLarge": {"size": 14, "lineHeight": 20, "weight": 500, "letterSpacing": 0.1},
        "labelMedium": {"size": 12, "lineHeight": 16, "weight": 500, "letterSpacing": 0.4}
    })

    // ---------- Layout grid ----------
    readonly property var grid: ({
        "unit": 20,
        "gutter": 12,
        "tile": 120,
        "tileWide": 252,
        "tileLarge": 252,
        "margin": 24
    })

    // ---------- Liquid glass recipe (Mobile-Design shared/glass.css) ----------
    readonly property int glassBlur: 24
    readonly property color glassDim: dark ? "#59000000" : "#33000000"
    readonly property color glassRegularBg: dark ? "#B3211F26" : "#CCFEF7FF"
    readonly property color glassClearBg: dark ? "#4DFFFFFF" : "#66FFFFFF"
    readonly property color glassBorder: dark ? "#2EFFFFFF" : "#24000000"
    readonly property color glassHairline: dark ? "#40FFFFFF" : "#B3FFFFFF"
    readonly property color glassFallbackBg: dark ? "#211F26" : "#F4F4F8"
    readonly property color scrim: dark ? "#8C000000" : "#66000000"

    // Legacy semantic aliases.
    readonly property color ink: content
    readonly property color paper: surface
    readonly property color chrome: surfaceContainer
    readonly property color chrome2: surfaceContainerHigh
    readonly property color line: outlineVariant
    readonly property color muted: contentVariant
    readonly property color hover: dark ? "#14FFFFFF" : "#14000000"
    readonly property color press: dark ? "#22FFFFFF" : "#22000000"

    readonly property string fontFamily: "Segoe UI"

    function withAlpha(c, a) {
        if (typeof c === "string") {
            var s = c
            if (s.charAt(0) === "#") {
                if (s.length === 7)
                    return Qt.rgba(parseInt(s.substr(1, 2), 16) / 255,
                                   parseInt(s.substr(3, 2), 16) / 255,
                                   parseInt(s.substr(5, 2), 16) / 255, a)
                if (s.length === 9)
                    return Qt.rgba(parseInt(s.substr(3, 2), 16) / 255,
                                   parseInt(s.substr(5, 2), 16) / 255,
                                   parseInt(s.substr(7, 2), 16) / 255, a)
            }
            return Qt.rgba(0, 0, 0, a)
        }
        return Qt.rgba(c.r, c.g, c.b, a)
    }

    // Readable foreground (dark ink or white) for an arbitrary background color.
    // Uses WCAG relative luminance so accent / theme changes stay legible.
    function contrastColor(c) {
        function linear(v) {
            return v <= 0.03928 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
        }
        var lum = 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b)
        return lum > 0.36 ? "#1D1B20" : "#FFFFFF"
    }
}
