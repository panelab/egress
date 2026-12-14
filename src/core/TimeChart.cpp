#include "TimeChart.h"

#include <QSGGeometryNode>
#include <QSGVertexColorMaterial>

TimeChart::TimeChart(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    connect(this, &TimeChart::dataChanged, this, &QQuickItem::update);
}

void TimeChart::geometryChange(const QRectF &n, const QRectF &o)
{
    QQuickItem::geometryChange(n, o);
    if (n.size() != o.size())
        update();
}

int TimeChart::indexAt(qreal x) const
{
    const qsizetype n = std::max(m_rx.size(), m_tx.size());
    if (n == 0 || width() <= 0)
        return -1;
    return int(std::clamp<qreal>(x / width() * n, 0, n - 1));
}

QSGNode *TimeChart::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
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
    const qsizetype n = std::max(m_rx.size(), m_tx.size());
    qreal peak = 0;
    for (qreal v : m_rx) peak = std::max(peak, v);
    for (qreal v : m_tx) peak = std::max(peak, v);
    if (peak != m_peak) {
        m_peak = peak;
        emit peakChanged();
    }

    QList<QSGGeometry::ColoredPoint2D> verts;
    const float w = float(width()), h = float(height());
    if (n > 0 && w > 0 && h > 0) {
        verts.reserve(n * 18);
        const float slot = w / float(n);
        const float gap = slot > 4 ? 1.5f : slot > 2 ? 1.0f : 0.0f;
        const float bw = std::max(1.0f, slot - gap);
        const float mid = h / 2, half = mid - 1;
        auto quad = [&](float x0, float y0, float x1, float y1, QColor c) {
            const float a = float(c.alphaF());
            auto v = [&](float x, float y) {
                QSGGeometry::ColoredPoint2D p;
                p.set(x, y, uchar(c.red() * a), uchar(c.green() * a), uchar(c.blue() * a), uchar(255 * a));
                return p;
            };
            verts << v(x0, y0) << v(x1, y0) << v(x0, y1) << v(x1, y0) << v(x1, y1) << v(x0, y1);
        };
        const bool sel = m_selFrom >= 0;
        for (qsizetype i = 0; i < n; ++i) {
            const float x = float(i) * slot;
            const qreal rx = i < m_rx.size() ? m_rx[i] : 0, tx = i < m_tx.size() ? m_tx[i] : 0;
            const bool in = !sel || (i >= m_selFrom && i <= m_selTo);
            const float dim = in ? (m_hover >= 0 && m_hover != i ? 0.75f : 1.0f) : 0.3f;
            if (rx <= 0 && tx <= 0) {
                quad(x, mid - 0.5f, x + bw, mid + 0.5f, m_track);
                continue;
            }
            QColor rc = m_rxColor, tc = m_txColor;
            rc.setAlphaF(rc.alphaF() * dim);
            tc.setAlphaF(tc.alphaF() * dim);
            const float rh = rx > 0 ? std::max(1.5f, float(rx / peak) * half) : 0;
            const float th = tx > 0 ? std::max(1.5f, float(tx / peak) * half) : 0;
            if (rh > 0)
                quad(x, mid - rh, x + bw, mid - 0.5f, rc);
            if (th > 0)
                quad(x, mid + 0.5f, x + bw, mid + th, tc);
        }
    }
    QSGGeometry *g = node->geometry();
    g->allocate(int(verts.size()));
    std::copy(verts.cbegin(), verts.cend(), g->vertexDataAsColoredPoint2D());
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}
