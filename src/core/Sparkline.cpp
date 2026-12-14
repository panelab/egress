#include "Sparkline.h"
#include "Stroke.h"

#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

Sparkline::Sparkline(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    connect(this, &Sparkline::styleChanged, this, &QQuickItem::update);
}

void Sparkline::setValues(const QList<qreal> &v)
{
    if (v == m_values)
        return;
    m_values = v;
    emit valuesChanged();
    update();
}

void Sparkline::setValues2(const QList<qreal> &v)
{
    if (v == m_values2)
        return;
    m_values2 = v;
    emit valuesChanged();
    update();
}

void Sparkline::geometryChange(const QRectF &n, const QRectF &o)
{
    QQuickItem::geometryChange(n, o);
    if (n.size() != o.size())
        update();
}

static QSGGeometry::ColoredPoint2D cv(float x, float y, const QColor &c)
{
    const float a = float(c.alphaF());
    QSGGeometry::ColoredPoint2D v;
    v.set(x, y, uchar(c.red() * a), uchar(c.green() * a), uchar(c.blue() * a), uchar(255 * a));
    return v;
}

QSGNode *Sparkline::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGGeometryNode *>(old);
    if (!node) {
        node = new QSGGeometryNode;
        auto *g = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
        g->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(g);
        node->setFlag(QSGNode::OwnsGeometry);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlag(QSGNode::OwnsMaterial);
    }

    const float w = float(width()), h = float(height());
    qreal peak = 0;
    for (qreal v : m_values) peak = std::max(peak, v);
    for (qreal v : m_values2) peak = std::max(peak, v);
    const int cap = std::max(2, m_capacity);
    QList<QSGGeometry::ColoredPoint2D> verts;

    if (w > 1 && h > 1) {
        if (m_bars) {
            // One bar per sample, newest on the right; a faint track marks idle samples.
            const float slot = w / float(cap);
            const float bw = std::max(1.0f, slot - 1.0f);
            QColor track = m_color;
            track.setAlphaF(0.18f);
            for (int i = 0; i < cap; ++i) {
                const int vi = int(m_values.size()) - cap + i;
                const qreal v = vi >= 0 ? m_values[vi] : 0;
                const float x = float(i) * slot;
                const float bh = peak > 0 && v > 0 ? std::max(1.5f, float(v / peak) * h) : 1.0f;
                const QColor c = v > 0 ? m_color : track;
                const auto a = cv(x, h - bh, c), b = cv(x + bw, h - bh, c), cc = cv(x, h, c), d = cv(x + bw, h, c);
                verts << a << b << cc << b << d << cc;
            }
        } else {
            const float step = w / float(cap - 1);
            const qreal top = std::max<qreal>(peak * 1.15, 1);
            auto series = [&](const QList<qreal> &vals, QColor c) {
                if (vals.size() < 2)
                    return;
                const float x0 = w - float(vals.size() - 1) * step;
                QList<QPointF> pts;
                pts.reserve(vals.size());
                for (int i = 0; i < vals.size(); ++i)
                    pts.append(QPointF(x0 + i * step, h - 1.0 - vals[i] / top * (h - 2.0)));
                QColor fill = c;
                fill.setAlphaF(0.14f);
                for (int i = 0; i + 1 < pts.size(); ++i) { // area under the line
                    const auto a = cv(float(pts[i].x()), float(pts[i].y()), fill), b = cv(float(pts[i + 1].x()), float(pts[i + 1].y()), fill);
                    const auto a0 = cv(float(pts[i].x()), h, fill), b0 = cv(float(pts[i + 1].x()), h, fill);
                    verts << a << b << a0 << b << b0 << a0;
                }
                appendStroke(verts, pts, 1.5f, c);
            };
            series(m_values2, m_color2);
            series(m_values, m_color);
        }
    }
    QSGGeometry *g = node->geometry();
    g->allocate(int(verts.size()));
    std::copy(verts.cbegin(), verts.cend(), g->vertexDataAsColoredPoint2D());
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}
