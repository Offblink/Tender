#pragma once

#include <QString>

/// Layered Esc resolution for the capture overlay (SPEC-CAPTURE §17.13).
/// QML checks the inner layers it owns (text editing, active drag, popovers)
/// first; this helper encodes the remaining priority order so it is testable
/// without a GUI.
namespace CaptureEscape {

enum class Action {
    None,
    CancelTextEdit,
    CancelDrag,
    ClosePopover,
    ClearSelection,
    DiscardRecording,
    CancelCountdown,
    CancelOcr,
    CloseOcrResult,
    ExitTool,
    DiscardEditing,
    CloseOverlay
};

struct LayerState {
    bool textEditing = false;
    bool dragging = false;
    bool popoverOpen = false;
    bool hasSelection = false;
    bool toolActive = false;
    QString state = QStringLiteral("idle");
    bool ocrFromEditor = false;
};

inline Action resolve(const LayerState &s)
{
    if (s.textEditing)
        return Action::CancelTextEdit;
    if (s.dragging)
        return Action::CancelDrag;
    if (s.popoverOpen)
        return Action::ClosePopover;
    if (s.state == QStringLiteral("selecting"))
        return Action::CloseOverlay;
    if (s.state == QStringLiteral("recording"))
        return Action::DiscardRecording;
    if (s.state == QStringLiteral("countdown"))
        return Action::CancelCountdown;
    if (s.state == QStringLiteral("ocrRunning"))
        return Action::CancelOcr;
    if (s.state == QStringLiteral("ocrResult"))
        return Action::CloseOcrResult;
    if (s.state == QStringLiteral("editing")) {
        if (s.toolActive)
            return Action::ExitTool;
        return Action::DiscardEditing;
    }
    return Action::None;
}

} // namespace CaptureEscape
