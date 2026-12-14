// 11To8 design tokens — M3 Expressive (springs, shapes, radii, glass).
// Values follow Mobile-Design's M3 Expressive tokens:
//   shared/tokens.css (shape scale, spring durations, type scale, color roles)
//   shared/glass.css  (glass recipe: dim 35%, regular bg, border/hairline)
// The shell runs on a dark surface; light roles are used by content pages.
pragma Singleton
import QtQuick

QtObject {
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

    // ---------- M3 dark color roles (shell surfaces) ----------
    readonly property color surface: "#141218"
    readonly property color surfaceContainerLowest: "#0F0D13"
    readonly property color surfaceContainerLow: "#1D1B20"
    readonly property color surfaceContainer: "#211F26"
    readonly property color surfaceContainerHigh: "#2B2930"
    readonly property color surfaceContainerHighest: "#36343B"
    readonly property color content: "#E6E0E9"
    readonly property color contentVariant: "#CAC4D0"
    readonly property color outline: "#938F99"
    readonly property color outlineVariant: "#49454F"
    readonly property color primary: "#D0BCFF"
    readonly property color contentPrimary: "#381E72"
    readonly property color primaryContainer: "#4F378B"
    readonly property color contentPrimaryContainer: "#EADDFF"
    readonly property color secondaryContainer: "#4A4458"
    readonly property color contentSecondaryContainer: "#E8DEF8"
    readonly property color tertiaryContainer: "#633B48"
    readonly property color contentTertiaryContainer: "#FFD8E4"
    readonly property color error: "#F2B8B5"
    readonly property color contentError: "#601410"

    // ---------- M3 light color roles (settings / app list pages) ----------
    readonly property color surfaceLight: "#FEF7FF"
    readonly property color surfaceContainerLowLight: "#F7F2FA"
    readonly property color surfaceContainerHighLight: "#ECE6F0"
    readonly property color contentLight: "#1D1B20"
    readonly property color contentVariantLight: "#49454F"
    readonly property color outlineLight: "#79747E"
    readonly property color outlineVariantLight: "#CAC4D0"
    readonly property color primaryLight: "#6750A4"
    readonly property color contentPrimaryLight: "#FFFFFF"
    readonly property color primaryContainerLight: "#EADDFF"
    readonly property color contentPrimaryContainerLight: "#21005D"

    // ---------- M3 Expressive springs / motion durations (ms) ----------
    readonly property int motionExpressiveFastSpatial: 350
    readonly property int motionExpressiveDefaultSpatial: 500
    readonly property int motionExpressiveSlowSpatial: 650
    readonly property int motionExpressiveFastEffects: 150
    readonly property int motionExpressiveDefaultEffects: 200
    readonly property int motionExpressiveSlowEffects: 300
    // Spatial springs overshoot; effects are critically damped (never bounce).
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

    // ---------- M3 Expressive type scale (baseline + emphasized) ----------
    // Keep the display/title/subtitle/body/caption names used across the shell
    // and expose the M3 role names for new components.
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

    // ---------- Layout grid (kept from the shell layout) ----------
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
    readonly property color glassDim: "#59000000"        // 35% dim layer
    readonly property color glassRegularBg: "#B3211F26"  // dark surface 70%
    readonly property color glassClearBg: "#4DFFFFFF"    // 30% white on media
    readonly property color glassBorder: "#2EFFFFFF"     // hairline border
    readonly property color glassHairline: "#40FFFFFF"   // top highlight
    readonly property color glassFallbackBg: "#F4F4F8"
    readonly property color scrim: "#8C000000"           // 55% black scrim

    // Semantic aliases used by existing components.
    readonly property color ink: contentLight
    readonly property color paper: surfaceLight
    readonly property color chrome: surfaceContainer
    readonly property color chrome2: surfaceContainerHigh
    readonly property color line: outlineVariantLight
    readonly property color muted: contentVariantLight
    readonly property color hover: "#14000000"
    readonly property color press: "#22000000"

    readonly property string fontFamily: "Segoe UI"

    function withAlpha(c, a) {
        return Qt.rgba(c.r, c.g, c.b, a)
    }
}
