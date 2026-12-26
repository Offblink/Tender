#include "core/ScrollCapture.h"

#include <QtGlobal>
#include <algorithm>
#include <cstring>

namespace {

constexpr int kSimilarSampleRows = 96;
constexpr int kSimilarSampleCols = 64;
constexpr int kIdenticalPixelDelta = 12;
constexpr qreal kSimilarMaxRatio = 0.01; // 1% differing samples still counts as "same frame"

constexpr int kShiftSampleRows = 32;
constexpr int kShiftSampleCols = 40;
constexpr int kShiftMinEvaluatedRows = 5;
constexpr qreal kShiftMedianLimit = 8.0;   // median row diff (0..255)
constexpr qreal kShiftRowTolerance = 14.0; // a row counts as matching under this diff
constexpr qreal kShiftMinCoverage = 0.55;
constexpr qreal kShiftScoreEpsilon = 0.25;
constexpr qreal kShiftCoverageEpsilon = 0.02;

constexpr qreal kStaticRowLimit = 3.0; // same-y row diff considered fixed
constexpr int kMinShiftOverlapPx = 16;

QImage asRgb32(const QImage &image)
{
    if (image.isNull())
        return QImage();
    if (image.format() == QImage::Format_RGB32 || image.format() == QImage::Format_ARGB32)
        return image;
    return image.convertToFormat(QImage::Format_RGB32);
}

inline int channelMaxDiff(QRgb a, QRgb b)
{
    return qMax(qAbs(qRed(a) - qRed(b)),
                qMax(qAbs(qGreen(a) - qGreen(b)), qAbs(qBlue(a) - qBlue(b))));
}

// Columns sampled for matching: skips the left/right edges (scrollbars and
// window borders change every step and are not part of the scrolled content).
QVector<int> sampleColumns(int width)
{
    QVector<int> xs;
    const int left = qMax(2, width / 25);
    const int right = qMax(left + 2, width - qMax(20, width / 24));
    const int avail = right - left;
    if (avail < 4)
        return xs;
    const int cols = qMin(kShiftSampleCols, avail);
    xs.reserve(cols);
    for (int i = 0; i < cols; ++i) {
        const int x = (cols <= 1) ? left : left + (i * (avail - 1)) / (cols - 1);
        xs.push_back(qBound(left, x, right - 1));
    }
    return xs;
}

// Rows whose sampled pixels are identical at the same y in both frames
// (sticky header/footer, or uninformative uniform background rows).
QVector<quint8> staticRowMask(const QImage &prev, const QImage &cur, const QVector<int> &xs)
{
    const int h = prev.height();
    QVector<quint8> fixed(h, 0);
    if (xs.isEmpty())
        return fixed;
    for (int y = 0; y < h; ++y) {
        const QRgb *pa = reinterpret_cast<const QRgb *>(prev.constScanLine(y));
        const QRgb *pb = reinterpret_cast<const QRgb *>(cur.constScanLine(y));
        qint64 sum = 0;
        for (int x : xs) {
            const QRgb a = pa[x];
            const QRgb b = pb[x];
            sum += qAbs(qRed(a) - qRed(b)) + qAbs(qGreen(a) - qGreen(b))
                + qAbs(qBlue(a) - qBlue(b));
        }
        const qreal mean = static_cast<qreal>(sum) / (3.0 * xs.size());
        fixed[y] = mean <= kStaticRowLimit ? 1 : 0;
    }
    return fixed;
}

} // namespace

ScrollCapture::ScrollCapture(int maxFrames, int maxHeight)
    : m_maxFrames(qMax(1, maxFrames))
    , m_maxHeight(qMax(1, maxHeight))
{
}

bool ScrollCapture::start(const QImage &firstFrame)
{
    const QImage frame = asRgb32(firstFrame);
    if (frame.isNull() || frame.width() <= 0 || frame.height() <= 0)
        return false;
    m_first = frame;
    m_prev = frame;
    m_tailStrips.clear();
    m_width = frame.width();
    m_viewHeight = frame.height();
    m_totalHeight = m_viewHeight;
    m_frameCount = 1;
    m_fixedBottom = -1;
    return true;
}

ScrollCapture::Step ScrollCapture::addFrame(const QImage &frameIn)
{
    Step step;
    if (!active())
        return step;
    const QImage frame = asRgb32(frameIn);
    if (frame.isNull() || frame.size() != m_prev.size()) {
        step.status = StepStatus::NoOverlap;
        return step;
    }
    if (m_frameCount >= m_maxFrames || m_totalHeight >= m_maxHeight) {
        step.status = StepStatus::LimitReached;
        return step;
    }
    if (framesSimilar(m_prev, frame)) {
        step.status = StepStatus::Unchanged;
        return step;
    }
    const ShiftMatch match = detectShift(m_prev, frame);
    if (match.shift <= 0) {
        step.status = StepStatus::NoOverlap;
        return step;
    }
    // A sticky footer band repeats at the bottom of every frame; never append
    // it as new content.
    const int bottom = staticBottomBand(m_prev, frame, match.shift);
    const int firstTrim = (m_fixedBottom < 0) ? bottom : 0;
    const int newTotal = m_totalHeight - firstTrim + match.shift;
    if (newTotal > m_maxHeight) {
        step.status = StepStatus::LimitReached;
        return step;
    }
    const int stripStart = m_viewHeight - bottom - match.shift;
    if (stripStart < 0) {
        step.status = StepStatus::NoOverlap;
        return step;
    }
    // Only the rows revealed below the previous viewport belong to the canvas:
    // the last `shift` rows of the new frame (above the fixed bottom band).
    QImage strip = frame.copy(0, stripStart, m_width, match.shift);
    if (strip.isNull()) {
        step.status = StepStatus::NoOverlap;
        return step;
    }
    if (m_fixedBottom < 0)
        m_fixedBottom = bottom;
    m_tailStrips.push_back(strip);
    m_prev = frame;
    m_totalHeight = newTotal;
    ++m_frameCount;
    step.status = StepStatus::Appended;
    step.shift = match.shift;
    return step;
}

QImage ScrollCapture::result() const
{
    if (m_first.isNull())
        return QImage();
    const int trim = qMax(0, m_fixedBottom);
    QImage out(m_width, m_totalHeight, QImage::Format_RGB32);
    if (out.isNull())
        return QImage();
    int y = 0;
    const auto blit = [&out, &y, this](const QImage &img, int startRow, int rows) {
        const int n = qMin(rows, out.height() - y);
        for (int row = 0; row < n; ++row) {
            std::memcpy(out.scanLine(y + row), img.constScanLine(startRow + row),
                        static_cast<size_t>(m_width) * 4);
        }
        y += qMax(0, n);
    };
    blit(m_first, 0, m_viewHeight - trim);
    for (const QImage &strip : m_tailStrips)
        blit(strip, 0, strip.height());
    return out;
}

bool ScrollCapture::framesSimilar(const QImage &aIn, const QImage &bIn)
{
    const QImage a = asRgb32(aIn);
    const QImage b = asRgb32(bIn);
    if (a.isNull() || b.isNull() || a.size() != b.size())
        return false;
    const int w = a.width();
    const int h = a.height();
    if (w <= 0 || h <= 0)
        return false;
    const int rows = qMin(h, kSimilarSampleRows);
    const int cols = qMin(w, kSimilarSampleCols);
    int diff = 0;
    int total = 0;
    for (int ri = 0; ri < rows; ++ri) {
        const int y = (ri * h + rows / 2) / rows;
        const QRgb *pa = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const QRgb *pb = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        for (int ci = 0; ci < cols; ++ci) {
            const int x = (ci * w + cols / 2) / cols;
            if (channelMaxDiff(pa[x], pb[x]) > kIdenticalPixelDelta)
                ++diff;
            ++total;
        }
    }
    return total > 0 && static_cast<qreal>(diff) / total <= kSimilarMaxRatio;
}

int ScrollCapture::minimumOverlap(int height)
{
    return qMax(16, qMin(height / 6, 64));
}

int ScrollCapture::staticBottomBand(const QImage &prevIn, const QImage &curIn, int shift)
{
    const QImage prev = asRgb32(prevIn);
    const QImage cur = asRgb32(curIn);
    if (prev.isNull() || cur.isNull() || prev.size() != cur.size())
        return 0;
    const QVector<int> xs = sampleColumns(prev.width());
    if (xs.isEmpty())
        return 0;
    const int h = prev.height();
    const QVector<quint8> fixed = staticRowMask(prev, cur, xs);
    int band = 0;
    while (band < h && fixed[h - 1 - band])
        ++band;
    const int cap = qMin(h / 3, qMax(0, h - shift - minimumOverlap(h)));
    return qMin(band, cap);
}

ScrollCapture::ShiftMatch ScrollCapture::detectShift(const QImage &prevIn, const QImage &curIn)
{
    ShiftMatch best;
    const QImage prev = asRgb32(prevIn);
    const QImage cur = asRgb32(curIn);
    if (prev.isNull() || cur.isNull() || prev.size() != cur.size())
        return best;
    const int w = prev.width();
    const int h = prev.height();
    if (w < 16 || h <= kMinShiftOverlapPx + 4)
        return best;
    const QVector<int> xs = sampleColumns(w);
    if (xs.isEmpty())
        return best;
    const QVector<quint8> fixed = staticRowMask(prev, cur, xs);
    const int maxShift = h - kMinShiftOverlapPx;

    QVector<qreal> rowDiffs(kShiftSampleRows);
    QVector<qreal> sorted(kShiftSampleRows);
    for (int shift = 1; shift <= maxShift; ++shift) {
        const int overlap = h - shift;
        int evaluated = 0;
        for (int r = 0; r < kShiftSampleRows; ++r) {
            const int rel = (r == kShiftSampleRows - 1)
                ? overlap - 1
                : static_cast<int>(((r + 0.5) * overlap) / kShiftSampleRows);
            // Skip sticky header/footer rows and uniform same-y rows: they
            // match any shift and would only dilute the score.
            if (fixed[rel] || fixed[shift + rel])
                continue;
            const QRgb *pa = reinterpret_cast<const QRgb *>(prev.constScanLine(shift + rel));
            const QRgb *pb = reinterpret_cast<const QRgb *>(cur.constScanLine(rel));
            qint64 sum = 0;
            for (int x : xs) {
                const QRgb ca = pa[x];
                const QRgb cb = pb[x];
                sum += qAbs(qRed(ca) - qRed(cb)) + qAbs(qGreen(ca) - qGreen(cb))
                    + qAbs(qBlue(ca) - qBlue(cb));
            }
            rowDiffs[evaluated++] = static_cast<qreal>(sum) / (3.0 * xs.size());
        }
        if (evaluated < kShiftMinEvaluatedRows)
            continue;
        sorted = rowDiffs;
        std::sort(sorted.begin(), sorted.begin() + evaluated);
        const qreal median = sorted[evaluated / 2];
        if (median > kShiftMedianLimit)
            continue;
        int good = 0;
        for (int i = 0; i < evaluated; ++i) {
            if (rowDiffs[i] <= kShiftRowTolerance)
                ++good;
        }
        const qreal coverage = static_cast<qreal>(good) / evaluated;
        if (coverage < kShiftMinCoverage)
            continue;
        const bool better = best.shift < 0
            || median < best.score - kShiftScoreEpsilon
            || (qAbs(median - best.score) <= kShiftScoreEpsilon
                && coverage > best.coverage + kShiftCoverageEpsilon);
        if (better) {
            best.shift = shift;
            best.score = median;
            best.coverage = coverage;
        }
    }
    return best;
}
