#pragma once

#include <QColor>
#include <QQuickItem>

// Two-series area chart (download / upload) drawn as scene-graph geometry: no CPU raster, no
// texture uploads. Geometry is rebuilt only when data or size changes.
class Sparkline : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QList<qreal> values READ values WRITE setValues NOTIFY valuesChanged)
    Q_PROPERTY(QList<qreal> values2 READ values2 WRITE setValues2 NOTIFY valuesChanged)
    Q_PROPERTY(QColor color MEMBER m_color NOTIFY styleChanged)
    Q_PROPERTY(QColor color2 MEMBER m_color2 NOTIFY styleChanged)
    Q_PROPERTY(int capacity MEMBER m_capacity NOTIFY styleChanged)
    Q_PROPERTY(bool bars MEMBER m_bars NOTIFY styleChanged) // per-sample bars instead of an area line

public:
    explicit Sparkline(QQuickItem *parent = nullptr);

    QList<qreal> values() const { return m_values; }
    void setValues(const QList<qreal> &v);
    QList<qreal> values2() const { return m_values2; }
    void setValues2(const QList<qreal> &v);

signals:
    void valuesChanged();
    void styleChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    QList<qreal> m_values, m_values2;
    QColor m_color{0x4c, 0xc2, 0xff};
    QColor m_color2{0xc0, 0x8b, 0xff};
    int m_capacity = 60;
    bool m_bars = false;
};
