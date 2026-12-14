#include "Topology.h"
#include "Stroke.h"

#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

#include <cmath>

Topology::Topology(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    connect(this, &Topology::styleChanged, this, [this] { relayout(); });
}

void Topology::setNodes(const QVariantList &n)
{
    if (n == m_nodes)
        return;
    m_nodes = n;
    emit nodesChanged();
    relayout();
}

void Topology::setHovered(const QString &h)
{
    if (h == m_hovered)
        return;
    m_hovered = h;
    emit hoveredChanged();
    update();
}

void Topology::geometryChange(const QRectF &n, const QRectF &o)
{
    QQuickItem::geometryChange(n, o);
    if (n.size() != o.size())
        relayout();
}

void Topology::relayout()
{
    const qreal w = width(), h = height();
    const QPointF c(w / 2, h / 2);
    m_rects.clear();
    QVariantMap layout;
    auto place = [&](const QString &key, const QPointF &center, const QSizeF &s) {
        const QRectF r(center.x() - s.width() / 2, center.y() - s.height() / 2, s.width(), s.height());
        m_rects.insert(key, r);
        layout.insert(key, r);
    };

    QStringList peers;
    QHash<QString, QString> via; // peer -> derp key
    QStringList derps;
    for (const QVariant &v : std::as_const(m_nodes)) {
        const QVariantMap n = v.toMap();
        const QString kind = n.value(QStringLiteral("kind")).toString();
        const QString key = n.value(QStringLiteral("key")).toString();
        if (kind == QLatin1String("self"))
            place(key, c, m_selfSize);
        else if (kind == QLatin1String("peer")) {
            peers.append(key);
            via.insert(key, n.value(QStringLiteral("via")).toString());
        } else if (kind == QLatin1String("derp"))
            derps.append(key);
    }

    // Peers on an ellipse that keeps every card inside the item.
    const qreal rx = std::max<qreal>(0, w / 2 - m_peerSize.width() / 2 - 4);
    const qreal ry = std::max<qreal>(0, h / 2 - m_peerSize.height() / 2 - 4);
    QHash<QString, QPointF> dir; // unit direction per peer
    // Half-step offset keeps cards off the top and bottom, where neighbours are closest.
    const double step = peers.isEmpty() ? 0 : 2 * M_PI / double(peers.size());
    for (qsizetype i = 0; i < peers.size(); ++i) {
        const double a = -M_PI / 2 + step / 2 + step * double(i);
        const QPointF u(std::cos(a), std::sin(a));
        dir.insert(peers[i], u);
        place(peers[i], c + QPointF(u.x() * rx, u.y() * ry), m_peerSize);
    }
    // Each relay sits between the device and the peers it relays (circular mean of their angles).
    for (const QString &d : std::as_const(derps)) {
        QPointF sum;
        for (auto it = via.cbegin(); it != via.cend(); ++it)
            if (it.value() == d)
                sum += dir.value(it.key());
        const qreal len = std::hypot(sum.x(), sum.y());
        const double base = len > 0 ? std::atan2(sum.y(), sum.x()) : 0;
        // First spot near the ideal one that touches no other card.
        QPointF best = c + QPointF(std::cos(base) * rx * 0.55, std::sin(base) * ry * 0.55);
        bool found = false;
        for (double f : {0.55, 0.45, 0.65, 0.38}) {
            for (double off : {0.0, 0.26, -0.26, 0.52, -0.52}) {
                const QPointF p = c + QPointF(std::cos(base + off) * rx * f, std::sin(base + off) * ry * f);
                const QRectF r = QRectF(p.x() - m_derpSize.width() / 2, p.y() - m_derpSize.height() / 2, m_derpSize.width(), m_derpSize.height())
                                     .adjusted(-6, -6, 6, 6);
                if (std::none_of(m_rects.cbegin(), m_rects.cend(), [&](const QRectF &o) { return o.intersects(r); })) {
                    best = p;
                    found = true;
                    break;
                }
            }
            if (found)
                break;
        }
        place(d, best, m_derpSize);
    }
    m_layout = layout;
    emit layoutChanged();
    update();
}

QSGNode *Topology::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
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

    QList<QSGGeometry::ColoredPoint2D> verts;
    const auto self = m_rects.constFind(QStringLiteral("self"));
    if (self != m_rects.cend()) {
        // Gentle curve between two centers, bowed sideways by 8% of the distance.
        auto link = [&](const QPointF &a, const QPointF &b, float width, QColor col, bool faded) {
            const QPointF mid = (a + b) / 2, d = b - a;
            const QPointF bow(-d.y() * 0.08, d.x() * 0.08);
            if (faded)
                col.setAlphaF(col.alphaF() * 0.2);
            appendStroke(verts, cubic(a, mid + bow, mid + bow, b, 32), width, col);
        };
        // Quiet links first, live ones on top.
        for (int pass = 0; pass < 2; ++pass)
            for (const QVariant &v : std::as_const(m_nodes)) {
                const QVariantMap n = v.toMap();
                if (n.value(QStringLiteral("kind")) != QLatin1String("peer"))
                    continue;
                const QString key = n.value(QStringLiteral("key")).toString();
                const QString l = n.value(QStringLiteral("link")).toString();
                const bool live = l == QLatin1String("direct") || l == QLatin1String("relay");
                if (live != (pass == 1))
                    continue;
                const auto p = m_rects.constFind(key);
                if (p == m_rects.cend())
                    continue;
                const bool faded = !m_hovered.isEmpty() && m_hovered != key && m_hovered != QLatin1String("self")
                    && m_hovered != n.value(QStringLiteral("via")).toString();
                if (l == QLatin1String("direct")) {
                    link(self->center(), p->center(), 2.25f, m_direct, faded);
                } else if (l == QLatin1String("relay")) {
                    const auto d = m_rects.constFind(n.value(QStringLiteral("via")).toString());
                    if (d != m_rects.cend()) {
                        link(self->center(), d->center(), 2.25f, m_relay, faded);
                        link(d->center(), p->center(), 2.25f, m_relay, faded);
                    } else {
                        link(self->center(), p->center(), 2.25f, m_relay, faded);
                    }
                } else {
                    QColor c = m_idle;
                    if (l == QLatin1String("offline"))
                        c.setAlphaF(c.alphaF() * 0.5);
                    link(self->center(), p->center(), 1.25f, c, faded);
                }
            }
    }
    QSGGeometry *g = node->geometry();
    g->allocate(int(verts.size()));
    std::copy(verts.cbegin(), verts.cend(), g->vertexDataAsColoredPoint2D());
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}
