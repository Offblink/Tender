#pragma once

#include <QImage>
#include <QVector>

/// Pure (GUI-free) long-screenshot stitching. Detects how many rows a new
/// viewport frame scrolled relative to the previous frame and appends the
/// newly revealed rows to a tall canvas.
///
/// Matching is tolerant to:
///  - fixed top/bottom bands (sticky headers/footers): rows that stay identical
///    at the same y in both frames are skipped while matching, and a fixed
///    bottom band is trimmed from appended strips so it is not duplicated;
///  - small animated regions (spinner, blinking caret): median row difference
///    instead of a pure pixel-equality requirement.
class ScrollCapture
{
public:
    enum class StepStatus {
        Appended,     // rows appended (shift > 0)
        Unchanged,    // frame looks identical to the previous one (bottom / not scrollable)
        NoOverlap,    // moved, but no reliable overlap found (jumped too far / animated)
        LimitReached, // max frames or max height reached before appending
    };

    struct Step {
        StepStatus status = StepStatus::NoOverlap;
        int shift = 0;
    };

    struct ShiftMatch {
        int shift = -1;       // -1 = no acceptable overlap
        qreal score = 255.0;  // median sampled row difference (0..255)
        qreal coverage = 0.0; // fraction of evaluated rows within tolerance
    };

    ScrollCapture(int maxFrames = 25, int maxHeight = 16000);

    /// Begins a session with the first (unscrolled) viewport frame.
    bool start(const QImage &firstFrame);
    /// Compares the latest frame with the previous one and appends new rows.
    Step addFrame(const QImage &frame);
    /// Composes the final tall image (first frame + appended bottom strips).
    QImage result() const;

    bool active() const { return !m_first.isNull(); }
    int frameCount() const { return m_frameCount; }
    int totalHeight() const { return m_totalHeight; }
    int viewportHeight() const { return m_viewHeight; }
    int width() const { return m_width; }

    /// True when two same-sized frames differ only in a tiny fraction of
    /// sampled pixels (blinking caret, small spinner, clock).
    static bool framesSimilar(const QImage &a, const QImage &b);
    /// Finds the vertical scroll offset between consecutive frames.
    static ShiftMatch detectShift(const QImage &prev, const QImage &cur);
    static int minimumOverlap(int height);
    /// Number of trailing rows that stayed identical at the same y across the
    /// two frames (sticky footer band), clamped so a usable overlap remains.
    static int staticBottomBand(const QImage &prev, const QImage &cur, int shift);

private:
    int m_maxFrames;
    int m_maxHeight;
    QImage m_first;
    QImage m_prev;
    QVector<QImage> m_tailStrips;
    int m_width = 0;
    int m_viewHeight = 0;
    int m_totalHeight = 0;
    int m_frameCount = 0;
    int m_fixedBottom = -1; // sticky bottom band measured on the first append
};
