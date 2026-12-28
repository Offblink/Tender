import QtQuick
import Tender

// Text with a named M3 type-scale role from Expressive.type.
// Usage: TenderText { role: "titleMedium"; text: "设置" }
// Replaces repeating font.family / font.pixelSize / font.weight everywhere.
Text {
    id: root
    property string role: "body"
    readonly property var scale: Expressive.type[role] !== undefined ? Expressive.type[role] : Expressive.type.body

    color: Expressive.content
    font.family: Expressive.fontFamily
    font.pixelSize: scale.size
    font.weight: scale.weight
}
