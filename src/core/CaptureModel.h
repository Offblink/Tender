#pragma once

#include <QColor>
#include <QImage>
#include <QPointF>
#include <QRect>
#include <QString>
#include <QVariantList>
#include <QVector>

struct CaptureItem {
    enum Type { Text, Pen, Arrow, Rect, Ellipse };
    Type type = Pen;
    QColor color = Qt::white;
    qreal width = 4.0;      // physical px stroke width
    qreal fontSize = 24.0;  // physical px (Text)
    QString text;
    QVector<QPointF> points; // global physical coords: Pen=polyline; Arrow=[start,end]; Rect/Ellipse=[p1,p2]; Text=[anchor top-left]
};

class CaptureModel {
public:
    CaptureModel();
    void clear();
    void addText(const QPointF &pos, const QString &text, const QColor &color, qreal fontSize);
    void addPenStroke(const QVector<QPointF> &points, const QColor &color, qreal width);
    void addArrow(const QPointF &from, const QPointF &to, const QColor &color, qreal width);
    void addShape(bool ellipse, const QPointF &from, const QPointF &to, const QColor &color, qreal width);
    int eraseAt(const QPointF &p);                 // remove topmost hit item, returns 1/0
    int eraseAlong(const QPointF &a, const QPointF &b); // remove all items hit by segment a-b (topmost first irrelevant), returns count
    // Batched erase: multiple eraseAt/eraseAlong calls within beginBatch/endBatch
    // create a single undo step.
    void beginBatch();
    void endBatch();
    void cancelBatch();
    bool batchActive() const { return m_batch; }
    const CaptureItem &itemAt(int index) const;
    bool updateItem(int index, const CaptureItem &item); // commits history
    bool updateText(int index, const QString &text, const QColor &color, qreal fontSize);
    bool moveItem(int index, const QPointF &newTopLeft); // text anchor (or first point)
    int hitTestIndex(const QPointF &p) const;      // topmost hit item index, -1 if none
    int hitTestTextIndex(const QPointF &p) const;  // topmost hit text item index, -1 if none
    static QRectF textBounds(const CaptureItem &item); // multi-line text bounding box
    bool undo();
    bool redo();
    bool canUndo() const;
    bool canRedo() const;
    int count() const;
    const QVector<CaptureItem> &items() const;
    QVariantList toVariantList() const; // each: {type: "text"|"pen"|"arrow"|"rect"|"ellipse", color: QColor, width: double, text: QString, fontSize: double, points: [x,y,x,y,...]}
    QImage render(const QRect &selectionPhysical, const QImage &base = QImage()) const; // output selectionPhysical.size(); if base valid and same size use as background, else transparent ARGB32_Premultiplied; items clipped to selection, coordinates translated by -selectionPhysical.topLeft().
    static bool hitTest(const CaptureItem &item, const QPointF &p);

private:
    QVector<CaptureItem> m_items;
    QVector<QVector<CaptureItem>> m_history; // snapshot stack, capacity 200
    int m_historyIndex = 0;
    bool m_batch = false;
    bool m_batchDirty = false;
    void commit();

    static bool hitTestSegment(const CaptureItem &item, const QPointF &a, const QPointF &b);
};
