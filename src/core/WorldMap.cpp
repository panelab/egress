#include "WorldMap.h"
#include "Stroke.h"
#include "geo/WorldData.h"

#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

WorldMap::WorldMap(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    connect(this, &WorldMap::styleChanged, this, [this] {
        m_dotsDirty = true;
        update();
    });
}

void WorldMap::setCountries(const QVariantList &c)
{
    if (c == m_countries)
        return;
    m_countries = c;
    emit countriesChanged();
    update();
}

void WorldMap::setOrigin(const QVariantMap &o)
{
    if (o == m_origin)
        return;
    m_origin = o;
    emit originChanged();
    update();
}

void WorldMap::setHovered(const QString &h)
{
    if (h == m_hovered)
        return;
    m_hovered = h;
    emit hoveredChanged();
    update();
}

void WorldMap::geometryChange(const QRectF &n, const QRectF &o)
{
    QQuickItem::geometryChange(n, o);
    if (n.size() == o.size())
        return;
    const qreal aspect = qreal(world::kCols) / world::kRows;
    qreal w = n.width(), h = w / aspect;
    if (h > n.height()) {
        h = n.height();
        w = h * aspect;
    }
    m_map = QRectF((n.width() - w) / 2, (n.height() - h) / 2, w, h);
    m_dotsDirty = true;
    emit mapRectChanged();
    update();
}

QPointF WorldMap::project(qreal lat, qreal lon) const
{
    const qreal span = world::kLatTop - world::kLatBottom;
    return QPointF(m_map.x() + (lon + 180) / 360 * m_map.width(), m_map.y() + (world::kLatTop - lat) / span * m_map.height());
}

QSGNode *WorldMap::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    QSGNode *root = old;
    QSGGeometryNode *dots, *arcs;
    if (!root) {
        root = new QSGNode;
        dots = new QSGGeometryNode;
        auto *dg = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 0);
        dg->setDrawingMode(QSGGeometry::DrawTriangles);
        dots->setGeometry(dg);
        dots->setFlag(QSGNode::OwnsGeometry);
        dots->setMaterial(new QSGFlatColorMaterial);
        dots->setFlag(QSGNode::OwnsMaterial);
        arcs = new QSGGeometryNode;
        auto *ag = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
        ag->setDrawingMode(QSGGeometry::DrawTriangles);
        arcs->setGeometry(ag);
        arcs->setFlag(QSGNode::OwnsGeometry);
        arcs->setMaterial(new QSGVertexColorMaterial);
        arcs->setFlag(QSGNode::OwnsMaterial);
        root->appendChildNode(dots);
        root->appendChildNode(arcs);
        m_dotsDirty = true;
    } else {
        dots = static_cast<QSGGeometryNode *>(root->childAtIndex(0));
        arcs = static_cast<QSGGeometryNode *>(root->childAtIndex(1));
    }

    if (m_dotsDirty) {
        m_dotsDirty = false;
        const qreal cell = m_map.width() / world::kCols;
        const float r = float(cell * 0.3);
        int land = 0;
        for (int row = 0; row < world::kRows; ++row)
            for (int col = 0; col < world::kCols; ++col)
                land += world::isLand(col, row);
        QSGGeometry *g = dots->geometry();
        g->allocate(land * 12); // hexagon = 4 triangles
        QSGGeometry::Point2D *v = g->vertexDataAsPoint2D();
        static const float hx[6] = {1.0f, 0.5f, -0.5f, -1.0f, -0.5f, 0.5f};
        static const float hy[6] = {0.0f, 0.866f, 0.866f, 0.0f, -0.866f, -0.866f};
        for (int row = 0; row < world::kRows; ++row)
            for (int col = 0; col < world::kCols; ++col) {
                if (!world::isLand(col, row))
                    continue;
                const float cx = float(m_map.x() + (col + 0.5) * cell), cy = float(m_map.y() + (row + 0.5) * cell);
                for (int t = 0; t < 4; ++t) { // fan from vertex 0
                    (v++)->set(cx + hx[0] * r, cy + hy[0] * r);
                    (v++)->set(cx + hx[t + 1] * r, cy + hy[t + 1] * r);
                    (v++)->set(cx + hx[t + 2] * r, cy + hy[t + 2] * r);
                }
            }
        static_cast<QSGFlatColorMaterial *>(dots->material())->setColor(m_dot);
        dots->markDirty(QSGNode::DirtyGeometry | QSGNode::DirtyMaterial);
    }

    QList<QSGGeometry::ColoredPoint2D> verts;
    if (!m_origin.isEmpty()) {
        const QPointF p0 = project(m_origin.value(QStringLiteral("lat")).toReal(), m_origin.value(QStringLiteral("lon")).toReal());
        const QString home = m_origin.value(QStringLiteral("iso")).toString();
        double maxRate = 0;
        for (const QVariant &v : m_countries)
            maxRate = std::max(maxRate, v.toMap().value(QStringLiteral("rate")).toDouble());
        for (int pass = 0; pass < 2; ++pass)
            for (const QVariant &v : m_countries) {
                const QVariantMap c = v.toMap();
                const double rate = c.value(QStringLiteral("rate")).toDouble();
                const QString iso = c.value(QStringLiteral("iso")).toString();
                if ((rate > 0) != (pass == 1) || iso == home)
                    continue;
                const QPointF p1 = project(c.value(QStringLiteral("lat")).toReal(), c.value(QStringLiteral("lon")).toReal());
                const QPointF mid = (p0 + p1) / 2;
                const qreal lift = std::hypot(p1.x() - p0.x(), p1.y() - p0.y()) * 0.28;
                const QPointF ctrl = mid - QPointF(0, lift);
                // quadratic as cubic
                const QPointF c0 = p0 + (ctrl - p0) * (2.0 / 3), c1 = p1 + (ctrl - p1) * (2.0 / 3);
                QColor col = rate > 0 ? m_arc : m_idle;
                if (!m_hovered.isEmpty() && iso != m_hovered)
                    col.setAlphaF(col.alphaF() * 0.2);
                const float width = maxRate > 0 && rate > 0 ? float(1.25 + 2.75 * std::sqrt(rate / maxRate)) : 1.0f;
                appendStroke(verts, cubic(p0, c0, c1, p1, 48), width, col);
            }
    }
    QSGGeometry *ag = arcs->geometry();
    ag->allocate(int(verts.size()));
    std::copy(verts.cbegin(), verts.cend(), ag->vertexDataAsColoredPoint2D());
    arcs->markDirty(QSGNode::DirtyGeometry);
    return root;
}
