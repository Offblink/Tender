import QtQuick
import Tender

// Semantic confirmation dialog built on the shared Dialog primitive.
// Same API as Dialog (show/close/open/hasCancel/accepted/cancelled) plus a
// `confirm(...)` helper for intent-revealing calls.
Dialog {
    id: root
    property bool destructive: false

    function confirm(t, m, acceptLabel, cancelLabel) {
        show(t, m, acceptLabel, cancelLabel)
    }
}
