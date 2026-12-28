// Reusable theme state for Tender's QML component library.
// The shell mirrors its settings into this singleton through ThemeBridge;
// reusable components read TenderTheme instead of the ShellController (`App`).
pragma Singleton
import QtQuick

QtObject {
    property bool dark: true
    // Hex strings, same shape as ShellController's accentColor/onAccentColor
    // properties so the ThemeBridge bindings are 1:1.
    property string accentColor: "#0050EF"
    property string accentInk: "#FFFFFF"
    property bool reducedMotion: false

    // Collapse an animation duration to 1 ms when reduced motion is requested.
    function ms(duration) {
        return reducedMotion ? 1 : duration
    }
}
