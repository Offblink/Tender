import QtQuick
import Tender

// Hairline divider. Set width/height explicitly (or use with Layouts).
Rectangle {
    property bool vertical: false
    implicitWidth: vertical ? 1 : 0
    implicitHeight: vertical ? 0 : 1
    color: Expressive.withAlpha(Expressive.outlineVariant, 0.5)
}
