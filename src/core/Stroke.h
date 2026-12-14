#pragma once

#include <QColor>
#include <QList>
#include <QPointF>
#include <QSGGeometry>

#include <cmath>

// Appends an antialiased polyline to a triangle list: a solid core plus a feathered edge that fades
// to transparent, so curves look smooth without MSAA. Colors are premultiplied (vertex color material).
inline void appendStroke(QList<QSGGeometry::ColoredPoint2D> &out, const QList<QPointF> &pts, float width, const QColor &color,
                         float feather = 0.8f)
{
    if (pts.size() < 2)
        return;
    const float a = float(color.alphaF());
    const uchar r = uchar(color.red() * a), g = uchar(color.green() * a), b = uchar(color.blue() * a), al = uchar(255 * a);
    const float half = std::max(0.25f, width / 2 - feather / 2);
    const float outer = half + feather;

    auto normalAt = [&](qsizetype i) {
        const QPointF d = pts[std::min(i + 1, pts.size() - 1)] - pts[std::max<qsizetype>(i - 1, 0)];
        const float len = float(std::hypot(d.x(), d.y()));
        return len > 0 ? QPointF(-d.y() / len, d.x() / len) : QPointF(0, 1);
    };
    auto vtx = [&](const QPointF &p, const QPointF &n, float off, bool solid) {
        QSGGeometry::ColoredPoint2D v;
        v.set(float(p.x() + n.x() * off), float(p.y() + n.y() * off), solid ? r : 0, solid ? g : 0, solid ? b : 0, solid ? al : 0);
        return v;
    };
    out.reserve(out.size() + (pts.size() - 1) * 18);
    QPointF n0 = normalAt(0);
    for (qsizetype i = 0; i + 1 < pts.size(); ++i) {
        const QPointF n1 = normalAt(i + 1);
        const QPointF &p0 = pts[i], &p1 = pts[i + 1];
        // three bands across the line: feather | core | feather
        const float offs[4] = {-outer, -half, half, outer};
        const bool solid[4] = {false, true, true, false};
        for (int band = 0; band < 3; ++band) {
            const auto a0 = vtx(p0, n0, offs[band], solid[band]), b0 = vtx(p0, n0, offs[band + 1], solid[band + 1]);
            const auto a1 = vtx(p1, n1, offs[band], solid[band]), b1 = vtx(p1, n1, offs[band + 1], solid[band + 1]);
            out << a0 << b0 << a1 << b0 << b1 << a1;
        }
        n0 = n1;
    }
}

inline QList<QPointF> cubic(const QPointF &p0, const QPointF &c0, const QPointF &c1, const QPointF &p1, int steps)
{
    QList<QPointF> pts;
    pts.reserve(steps + 1);
    for (int i = 0; i <= steps; ++i) {
        const double t = double(i) / steps, u = 1 - t;
        pts.append(u * u * u * p0 + 3 * u * u * t * c0 + 3 * u * t * t * c1 + t * t * t * p1);
    }
    return pts;
}
