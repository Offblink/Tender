#include "core/CaptureModel.h"

#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kHistoryCapacity = 200;

inline qreal dot(const QPointF &a, const QPointF &b) { return a.x() * b.x() + a.y() * b.y(); }
inline qreal cross(const QPointF &a, const QPointF &b) { return a.x() * b.y() - a.y() * b.x(); }

QPointF normalized(const QPointF &v)
{
    const qreal len = std::hypot(v.x(), v.y());
    if (len < 1e-9)
        return QPointF(1.0, 0.0);
    return QPointF(v.x() / len, v.y() / len);
}

qreal distancePointSegment(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const qreal len2 = dot(ab, ab);
    if (len2 < 1e-12)
        return std::hypot(p.x() - a.x(), p.y() - a.y());
    qreal t = dot(p - a, ab) / len2;
    t = std::clamp(t, qreal(0.0), qreal(1.0));
    const QPointF proj = a + ab * t;
    return std::hypot(p.x() - proj.x(), p.y() - proj.y());
}

bool segmentsIntersect(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d)
{
    const QPointF r = b - a;
    const QPointF s = d - c;
    const qreal denom = cross(r, s);
    const QPointF ca = c - a;
    if (std::abs(denom) < 1e-12) {
        // Parallel / collinear: treat collinear overlap as intersection.
        if (std::abs(cross(ca, r)) > 1e-9)
            return false;
        const qreal len2 = dot(r, r);
        if (len2 < 1e-12)
            return distancePointSegment(c, a, b) < 1e-9 && distancePointSegment(d, a, b) < 1e-9;
        qreal t0 = dot(c - a, r) / len2;
        qreal t1 = dot(d - a, r) / len2;
        if (t0 > t1)
            std::swap(t0, t1);
        return !(t1 < 0.0 || t0 > 1.0);
    }
    const qreal t = cross(ca, s) / denom;
    const qreal u = cross(ca, r) / denom;
    constexpr qreal eps = 1e-9;
    return t >= -eps && t <= 1.0 + eps && u >= -eps && u <= 1.0 + eps;
}

qreal distanceSegmentSegment(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d)
{
    if (segmentsIntersect(a, b, c, d))
        return 0.0;
    return std::min({distancePointSegment(a, c, d), distancePointSegment(b, c, d),
                     distancePointSegment(c, a, b), distancePointSegment(d, a, b)});
}

bool pointInTriangle(const QPointF &p, const QPointF &t0, const QPointF &t1, const QPointF &t2)
{
    const qreal d1 = cross(t1 - t0, p - t0);
    const qreal d2 = cross(t2 - t1, p - t1);
    const qreal d3 = cross(t0 - t2, p - t2);
    const bool hasNeg = (d1 < -1e-9) || (d2 < -1e-9) || (d3 < -1e-9);
    const bool hasPos = (d1 > 1e-9) || (d2 > 1e-9) || (d3 > 1e-9);
    return !(hasNeg && hasPos);
}

bool segmentIntersectsTriangle(const QPointF &a, const QPointF &b,
                               const QPointF &t0, const QPointF &t1, const QPointF &t2)
{
    if (pointInTriangle(a, t0, t1, t2) || pointInTriangle(b, t0, t1, t2))
        return true;
    return segmentsIntersect(a, b, t0, t1)
        || segmentsIntersect(a, b, t1, t2)
        || segmentsIntersect(a, b, t2, t0);
}

QRectF normalizedRect(const QPointF &a, const QPointF &b)
{
    return QRectF(QPointF(std::min(a.x(), b.x()), std::min(a.y(), b.y())),
                  QPointF(std::max(a.x(), b.x()), std::max(a.y(), b.y()))).normalized();
}

QRectF inflatedRect(const QPointF &a, const QPointF &b, qreal inflate)
{
    return normalizedRect(a, b).adjusted(-inflate, -inflate, inflate, inflate);
}

bool segmentIntersectsRect(const QPointF &a, const QPointF &b, const QRectF &r)
{
    if (r.contains(a) || r.contains(b))
        return true;
    const QPointF tl = r.topLeft();
    const QPointF tr = r.topRight();
    const QPointF br = r.bottomRight();
    const QPointF bl = r.bottomLeft();
    return segmentsIntersect(a, b, tl, tr)
        || segmentsIntersect(a, b, tr, br)
        || segmentsIntersect(a, b, br, bl)
        || segmentsIntersect(a, b, bl, tl);
}

bool segmentIntersectsEllipse(const QPointF &a, const QPointF &b, const QRectF &r)
{
    const qreal rx = r.width() / 2.0;
    const qreal ry = r.height() / 2.0;
    const QPointF c = r.center();
    if (rx < 1e-6 || ry < 1e-6)
        return segmentIntersectsRect(a, b, r);
    const QPointF na((a.x() - c.x()) / rx, (a.y() - c.y()) / ry);
    const QPointF nb((b.x() - c.x()) / rx, (b.y() - c.y()) / ry);
    const auto inside = [](const QPointF &p) { return dot(p, p) <= 1.0 + 1e-9; };
    if (inside(na) || inside(nb))
        return true;
    // Distance from origin to normalized segment <= 1.
    const QPointF ab = nb - na;
    const qreal len2 = dot(ab, ab);
    qreal t = len2 > 1e-12 ? dot(QPointF(-na.x(), -na.y()), ab) / len2 : 0.0;
    t = std::clamp(t, qreal(0.0), qreal(1.0));
    const QPointF proj = na + ab * t;
    return dot(proj, proj) <= 1.0 + 1e-9;
}

struct ArrowGeometry {
    QPointF tip;
    QPointF baseCenter;
    QPointF barb1;
    QPointF barb2;
    qreal headSize;
};

ArrowGeometry arrowGeometry(const CaptureItem &item)
{
    const QPointF from = item.points.value(0);
    const QPointF to = item.points.value(1, from);
    const QPointF dir = normalized(to - from);
    const QPointF perp(-dir.y(), dir.x());
    const qreal headSize = std::max(qreal(10.0), item.width * 3.5);
    ArrowGeometry g;
    g.headSize = headSize;
    g.tip = to;
    g.baseCenter = to - dir * headSize;
    const qreal half = headSize * 0.55;
    g.barb1 = g.baseCenter + perp * half;
    g.barb2 = g.baseCenter - perp * half;
    return g;
}

QFont itemFont(const CaptureItem &item)
{
    QFont font(QStringLiteral("Segoe UI"));
    font.setPixelSize(std::max(1, qRound(item.fontSize)));
    font.setWeight(QFont::DemiBold);
    return font;
}

QRectF multiLineTextBounds(const CaptureItem &item)
{
    if (item.points.isEmpty() || item.text.isEmpty())
        return QRectF();
    const QFontMetricsF fm(itemFont(item));
    const QStringList lines = item.text.split(QLatin1Char('\n'));
    qreal maxWidth = 0.0;
    for (const QString &line : lines)
        maxWidth = std::max(maxWidth, fm.horizontalAdvance(line));
    const qreal height = std::max<qreal>(fm.height(), fm.lineSpacing() * lines.size());
    return QRectF(item.points.at(0), QSizeF(std::max<qreal>(maxWidth, 1.0),
                                            std::max<qreal>(height, 1.0)));
}

QColor safeColor(const QColor &c)
{
    return c.isValid() ? c : QColor(Qt::white);
}

QString typeName(CaptureItem::Type type)
{
    switch (type) {
    case CaptureItem::Text: return QStringLiteral("text");
    case CaptureItem::Pen: return QStringLiteral("pen");
    case CaptureItem::Arrow: return QStringLiteral("arrow");
    case CaptureItem::Rect: return QStringLiteral("rect");
    case CaptureItem::Ellipse: return QStringLiteral("ellipse");
    }
    return QStringLiteral("pen");
}

} // namespace

CaptureModel::CaptureModel()
{
    m_history.append(m_items);
    m_historyIndex = 0;
}

void CaptureModel::clear()
{
    m_items.clear();
    m_history.clear();
    m_history.append(m_items);
    m_historyIndex = 0;
}

void CaptureModel::commit()
{
    while (m_history.size() > m_historyIndex + 1)
        m_history.removeLast();
    m_history.append(m_items);
    if (m_history.size() > kHistoryCapacity) {
        const int drop = m_history.size() - kHistoryCapacity;
        m_history.remove(0, drop);
    }
    m_historyIndex = m_history.size() - 1;
}

void CaptureModel::addText(const QPointF &pos, const QString &text, const QColor &color, qreal fontSize)
{
    CaptureItem item;
    item.type = CaptureItem::Text;
    item.color = safeColor(color);
    item.fontSize = fontSize > 0.0 ? fontSize : 24.0;
    item.text = text;
    item.points = {pos};
    m_items.append(item);
    commit();
}

void CaptureModel::addPenStroke(const QVector<QPointF> &points, const QColor &color, qreal width)
{
    if (points.isEmpty())
        return;
    CaptureItem item;
    item.type = CaptureItem::Pen;
    item.color = safeColor(color);
    item.width = width > 0.0 ? width : 1.0;
    item.points = points;
    m_items.append(item);
    commit();
}

void CaptureModel::addArrow(const QPointF &from, const QPointF &to, const QColor &color, qreal width)
{
    CaptureItem item;
    item.type = CaptureItem::Arrow;
    item.color = safeColor(color);
    item.width = width > 0.0 ? width : 1.0;
    item.points = {from, to};
    m_items.append(item);
    commit();
}

void CaptureModel::addShape(bool ellipse, const QPointF &from, const QPointF &to, const QColor &color, qreal width)
{
    CaptureItem item;
    item.type = ellipse ? CaptureItem::Ellipse : CaptureItem::Rect;
    item.color = safeColor(color);
    item.width = width > 0.0 ? width : 1.0;
    item.points = {from, to};
    m_items.append(item);
    commit();
}

int CaptureModel::eraseAt(const QPointF &p)
{
    for (int i = m_items.size() - 1; i >= 0; --i) {
        if (hitTest(m_items.at(i), p)) {
            m_items.removeAt(i);
            if (m_batch)
                m_batchDirty = true;
            else
                commit();
            return 1;
        }
    }
    return 0;
}

int CaptureModel::eraseAlong(const QPointF &a, const QPointF &b)
{
    int removed = 0;
    for (int i = m_items.size() - 1; i >= 0; --i) {
        if (hitTestSegment(m_items.at(i), a, b)) {
            m_items.removeAt(i);
            ++removed;
        }
    }
    if (removed > 0) {
        if (m_batch)
            m_batchDirty = true;
        else
            commit();
    }
    return removed;
}

void CaptureModel::beginBatch()
{
    m_batch = true;
    m_batchDirty = false;
}

void CaptureModel::endBatch()
{
    const bool dirty = m_batch && m_batchDirty;
    m_batch = false;
    m_batchDirty = false;
    if (dirty)
        commit();
}

void CaptureModel::cancelBatch()
{
    if (!m_batch)
        return;
    m_batch = false;
    m_batchDirty = false;
    if (m_historyIndex >= 0 && m_historyIndex < m_history.size())
        m_items = m_history.at(m_historyIndex);
}

const CaptureItem &CaptureModel::itemAt(int index) const
{
    static const CaptureItem empty;
    if (index < 0 || index >= m_items.size())
        return empty;
    return m_items.at(index);
}

bool CaptureModel::updateItem(int index, const CaptureItem &item)
{
    if (index < 0 || index >= m_items.size())
        return false;
    m_items[index] = item;
    commit();
    return true;
}

bool CaptureModel::updateText(int index, const QString &text, const QColor &color, qreal fontSize)
{
    if (index < 0 || index >= m_items.size() || m_items.at(index).type != CaptureItem::Text)
        return false;
    CaptureItem &item = m_items[index];
    item.text = text;
    item.color = safeColor(color);
    item.fontSize = fontSize > 0.0 ? fontSize : 24.0;
    commit();
    return true;
}

bool CaptureModel::moveItem(int index, const QPointF &newTopLeft)
{
    if (index < 0 || index >= m_items.size())
        return false;
    CaptureItem &item = m_items[index];
    if (item.points.isEmpty())
        item.points.append(newTopLeft);
    else
        item.points[0] = newTopLeft;
    commit();
    return true;
}

int CaptureModel::hitTestIndex(const QPointF &p) const
{
    for (int i = m_items.size() - 1; i >= 0; --i) {
        if (hitTest(m_items.at(i), p))
            return i;
    }
    return -1;
}

int CaptureModel::hitTestTextIndex(const QPointF &p) const
{
    for (int i = m_items.size() - 1; i >= 0; --i) {
        const CaptureItem &item = m_items.at(i);
        if (item.type == CaptureItem::Text && hitTest(item, p))
            return i;
    }
    return -1;
}

QRectF CaptureModel::textBounds(const CaptureItem &item)
{
    return multiLineTextBounds(item);
}

bool CaptureModel::undo()
{
    if (!canUndo())
        return false;
    --m_historyIndex;
    m_items = m_history.at(m_historyIndex);
    return true;
}

bool CaptureModel::redo()
{
    if (!canRedo())
        return false;
    ++m_historyIndex;
    m_items = m_history.at(m_historyIndex);
    return true;
}

bool CaptureModel::canUndo() const
{
    return m_historyIndex > 0;
}

bool CaptureModel::canRedo() const
{
    return m_historyIndex + 1 < m_history.size();
}

int CaptureModel::count() const
{
    return m_items.size();
}

const QVector<CaptureItem> &CaptureModel::items() const
{
    return m_items;
}

QVariantList CaptureModel::toVariantList() const
{
    QVariantList list;
    list.reserve(m_items.size());
    for (const CaptureItem &item : m_items) {
        QVariantMap map;
        map.insert(QStringLiteral("type"), typeName(item.type));
        map.insert(QStringLiteral("color"), item.color);
        map.insert(QStringLiteral("width"), item.width);
        map.insert(QStringLiteral("text"), item.text);
        map.insert(QStringLiteral("fontSize"), item.fontSize);
        QVariantList pts;
        pts.reserve(item.points.size() * 2);
        for (const QPointF &pt : item.points) {
            pts.append(pt.x());
            pts.append(pt.y());
        }
        map.insert(QStringLiteral("points"), pts);
        list.append(map);
    }
    return list;
}

bool CaptureModel::hitTest(const CaptureItem &item, const QPointF &p)
{
    switch (item.type) {
    case CaptureItem::Pen: {
        if (item.points.isEmpty())
            return false;
        const qreal tol = std::max(item.width / 2.0 + 6.0, 8.0);
        if (item.points.size() == 1)
            return distancePointSegment(p, item.points.at(0), item.points.at(0)) <= tol;
        for (int i = 1; i < item.points.size(); ++i) {
            if (distancePointSegment(p, item.points.at(i - 1), item.points.at(i)) <= tol)
                return true;
        }
        return false;
    }
    case CaptureItem::Arrow: {
        if (item.points.isEmpty())
            return false;
        const QPointF from = item.points.at(0);
        const QPointF to = item.points.size() > 1 ? item.points.at(1) : from;
        const qreal tol = std::max(item.width / 2.0 + 6.0, 8.0);
        if (distancePointSegment(p, from, to) <= tol)
            return true;
        const ArrowGeometry g = arrowGeometry(item);
        if (pointInTriangle(p, g.tip, g.barb1, g.barb2))
            return true;
        return std::hypot(p.x() - g.tip.x(), p.y() - g.tip.y()) <= g.headSize * 0.5;
    }
    case CaptureItem::Rect: {
        if (item.points.size() < 2)
            return false;
        const QRectF r = inflatedRect(item.points.at(0), item.points.at(1),
                                      std::max(item.width / 2.0 + 4.0, 6.0));
        return r.contains(p);
    }
    case CaptureItem::Ellipse: {
        if (item.points.size() < 2)
            return false;
        const QRectF r = normalizedRect(item.points.at(0), item.points.at(1));
        return r.contains(p);
    }
    case CaptureItem::Text: {
        if (item.points.isEmpty() || item.text.isEmpty())
            return false;
        return multiLineTextBounds(item).adjusted(-4, -4, 4, 4).contains(p);
    }
    }
    return false;
}

bool CaptureModel::hitTestSegment(const CaptureItem &item, const QPointF &a, const QPointF &b)
{
    if (hitTest(item, a) || hitTest(item, b))
        return true;

    switch (item.type) {
    case CaptureItem::Pen: {
        if (item.points.isEmpty())
            return false;
        const qreal tol = std::max(item.width / 2.0 + 6.0, 8.0);
        if (item.points.size() == 1)
            return distancePointSegment(item.points.at(0), a, b) <= tol;
        for (int i = 1; i < item.points.size(); ++i) {
            if (distanceSegmentSegment(a, b, item.points.at(i - 1), item.points.at(i)) <= tol)
                return true;
        }
        return false;
    }
    case CaptureItem::Arrow: {
        if (item.points.isEmpty())
            return false;
        const QPointF from = item.points.at(0);
        const QPointF to = item.points.size() > 1 ? item.points.at(1) : from;
        const qreal tol = std::max(item.width / 2.0 + 6.0, 8.0);
        if (distanceSegmentSegment(a, b, from, to) <= tol)
            return true;
        const ArrowGeometry g = arrowGeometry(item);
        if (segmentIntersectsTriangle(a, b, g.tip, g.barb1, g.barb2))
            return true;
        return distancePointSegment(g.tip, a, b) <= g.headSize * 0.5;
    }
    case CaptureItem::Rect: {
        if (item.points.size() < 2)
            return false;
        const QRectF r = inflatedRect(item.points.at(0), item.points.at(1),
                                      std::max(item.width / 2.0 + 4.0, 6.0));
        return segmentIntersectsRect(a, b, r);
    }
    case CaptureItem::Ellipse: {
        if (item.points.size() < 2)
            return false;
        const QRectF r = normalizedRect(item.points.at(0), item.points.at(1));
        return segmentIntersectsEllipse(a, b, r);
    }
    case CaptureItem::Text: {
        if (item.points.isEmpty() || item.text.isEmpty())
            return false;
        return segmentIntersectsRect(a, b, multiLineTextBounds(item).adjusted(-4, -4, 4, 4));
    }
    }
    return false;
}

QImage CaptureModel::render(const QRect &selectionPhysical, const QImage &base) const
{
    if (selectionPhysical.width() <= 0 || selectionPhysical.height() <= 0)
        return QImage();

    QImage out;
    if (!base.isNull() && base.size() == selectionPhysical.size()) {
        out = base.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    } else {
        out = QImage(selectionPhysical.size(), QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
    }

    QPainter painter(&out);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setClipRect(out.rect());
    painter.translate(-selectionPhysical.topLeft());

    for (const CaptureItem &item : m_items) {
        const QColor color = safeColor(item.color);
        const qreal width = item.width > 0.0 ? item.width : 1.0;

        switch (item.type) {
        case CaptureItem::Pen: {
            if (item.points.isEmpty())
                break;
            if (item.points.size() == 1) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(color);
                painter.drawEllipse(item.points.at(0), width / 2.0, width / 2.0);
                break;
            }
            QPainterPath path(item.points.at(0));
            for (int i = 1; i < item.points.size(); ++i)
                path.lineTo(item.points.at(i));
            QPen pen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
            break;
        }
        case CaptureItem::Arrow: {
            if (item.points.isEmpty())
                break;
            const QPointF from = item.points.at(0);
            const QPointF to = item.points.size() > 1 ? item.points.at(1) : from;
            const QPointF delta = to - from;
            if (std::hypot(delta.x(), delta.y()) < 1e-6) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(color);
                painter.drawEllipse(from, width / 2.0, width / 2.0);
                break;
            }
            const ArrowGeometry g = arrowGeometry(item);
            QPen pen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            // Stop the shaft at the base center so the round cap stays inside the head.
            painter.drawLine(from, g.baseCenter);
            QPolygonF head;
            head << g.tip << g.barb1 << g.barb2;
            painter.setPen(Qt::NoPen);
            painter.setBrush(color);
            painter.drawPolygon(head);
            break;
        }
        case CaptureItem::Rect: {
            if (item.points.size() < 2)
                break;
            const QRectF r = normalizedRect(item.points.at(0), item.points.at(1));
            if (r.width() < 1e-6 || r.height() < 1e-6)
                break;
            QPen pen(color, width, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(r);
            break;
        }
        case CaptureItem::Ellipse: {
            if (item.points.size() < 2)
                break;
            const QRectF r = normalizedRect(item.points.at(0), item.points.at(1));
            if (r.width() < 1e-6 || r.height() < 1e-6)
                break;
            QPen pen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(r);
            break;
        }
        case CaptureItem::Text: {
            if (item.points.isEmpty() || item.text.isEmpty())
                break;
            const QPointF anchor = item.points.at(0);
            const QFont font = itemFont(item);
            painter.setFont(font);
            const QPointF shadowOffset(1.5, 1.5);
            const int textFlags = Qt::AlignLeft | Qt::AlignTop | Qt::TextDontClip;
            painter.setPen(QColor(0, 0, 0, 170));
            painter.drawText(QRectF(anchor.x() + shadowOffset.x(),
                                    anchor.y() + shadowOffset.y(), 1e6, 1e6),
                             textFlags, item.text);
            painter.setPen(color);
            painter.drawText(QRectF(anchor.x(), anchor.y(), 1e6, 1e6), textFlags, item.text);
            break;
        }
        }
    }

    painter.end();
    return out;
}
