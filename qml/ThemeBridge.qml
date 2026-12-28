import QtQuick
import Tender

// Single point where the shell's theme settings feed the reusable
// TenderTheme singleton. Component-library QML never references `App`.
QtObject {
    property bool live: true

    property Binding darkBinding: Binding { target: TenderTheme; property: "dark"; value: App.darkTheme; when: live }
    property Binding accentBinding: Binding { target: TenderTheme; property: "accentColor"; value: App.accentColor; when: live }
    property Binding accentInkBinding: Binding { target: TenderTheme; property: "accentInk"; value: App.onAccentColor; when: live }
    property Binding reducedMotionBinding: Binding { target: TenderTheme; property: "reducedMotion"; value: App.reducedMotion; when: live }
}
