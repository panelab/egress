#include "FlowGraph.h"
#include "Stroke.h"

#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

FlowGraph::FlowGraph(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    connect(this, &FlowGraph::styleChanged, this, [this] { relayout(); });
}

void FlowGraph::setNodes(const QVariantList &n)
{
    if (n == m_nodes)
        return;
    m_nodes = n;
    emit nodesChanged();
    relayout();
}

void FlowGraph::setEdges(const QVariantList &e)
{
    if (e == m_edges)
        return;
    m_edges = e;
    emit edgesChanged();
    update();
}

void FlowGraph::setHovered(const QString &h)
{
    if (h == m_hovered)
        return;
    m_hovered = h;
    emit hoveredChanged();
    update();
}

void FlowGraph::geometryChange(const QRectF &n, const QRectF &o)
{
    QQuickItem::geometryChange(n, o);
    if (n.size() != o.size())
        relayout();
}

void FlowGraph::relayout()
{
    const qreal w = width(), h = height();
    const QSizeF sizes[3] = {m_appSize, m_routeSize, m_destSize};
    QList<QString> cols[3];
    for (const QVariant &v : m_nodes) {
        const QVariantMap n = v.toMap();
        const int c = n.value(QStringLiteral("col")).toInt();
        if (c >= 0 && c < 3)
            cols[c].append(n.value(QStringLiteral("key")).toString());
    }
    const qreal x0 = 0;
    const qreal x2 = std::max(x0 + sizes[0].width() + sizes[1].width() + 80, w - sizes[2].width());
    const qreal x1 = (x0 + sizes[0].width() + x2) / 2 - sizes[1].width() / 2;
    const qreal xs[3] = {x0, x1, x2};

    m_rects.clear();
    QVariantMap layout;
    const qreal avail = std::max<qreal>(0, h - m_top);
    for (int c = 0; c < 3; ++c) {
        const qsizetype n = cols[c].size();
        if (!n)
            continue;
        // Even slots, but never spread further apart than a comfortable gap.
        const qreal slot = std::min(avail / n, sizes[c].height() + (c == 1 ? 40 : 20));
        const qreal start = m_top + (avail - slot * n) / 2;
        for (qsizetype i = 0; i < n; ++i) {
            const QRectF r(xs[c], start + slot * i + (slot - sizes[c].height()) / 2, sizes[c].width(), sizes[c].height());
            m_rects.insert(cols[c][i], r);
            layout.insert(cols[c][i], r);
        }
    }
    for (int c = 0; c < 3; ++c) // column headings
        layout.insert(QStringLiteral("#%1").arg(c), QRectF(xs[c], 0, sizes[c].width(), m_top));
    m_layout = layout;
    emit layoutChanged();
    update();
}

QSGNode *FlowGraph::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGGeometryNode *>(old);
    if (!node) {
        node = new QSGGeometryNode;
        auto *geom = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
        geom->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geom);
        node->setFlag(QSGNode::OwnsGeometry);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlag(QSGNode::OwnsMaterial);
    }

    double maxRate = 0;
    for (const QVariant &v : m_edges)
        maxRate = std::max(maxRate, v.toMap().value(QStringLiteral("rate")).toDouble());

    QList<QSGGeometry::ColoredPoint2D> verts;
    // Idle edges first, active ones on top.
    for (int pass = 0; pass < 2; ++pass) {
        for (const QVariant &v : m_edges) {
            const QVariantMap e = v.toMap();
            const double rate = e.value(QStringLiteral("rate")).toDouble();
            if ((rate > 0) != (pass == 1))
                continue;
            const QString from = e.value(QStringLiteral("from")).toString(), to = e.value(QStringLiteral("to")).toString();
            const auto a = m_rects.constFind(from), b = m_rects.constFind(to);
            if (a == m_rects.cend() || b == m_rects.cend())
                continue;
            const QPointF p0(a->right(), a->center().y()), p1(b->left(), b->center().y());
            const qreal dx = (p1.x() - p0.x()) * 0.5;
            const float width = maxRate > 0 && rate > 0 ? float(1.5 + 3.5 * std::sqrt(rate / maxRate)) : 1.25f;
            QColor c = rate > 0 ? m_active : m_line;
            if (!m_hovered.isEmpty() && from != m_hovered && to != m_hovered)
                c.setAlphaF(c.alphaF() * 0.2);
            appendStroke(verts, cubic(p0, p0 + QPointF(dx, 0), p1 - QPointF(dx, 0), p1, 40), width, c);
        }
    }
    QSGGeometry *g = node->geometry();
    g->allocate(int(verts.size()));
    std::copy(verts.cbegin(), verts.cend(), g->vertexDataAsColoredPoint2D());
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}
