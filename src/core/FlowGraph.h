#pragma once

#include <QColor>
#include <QQuickItem>
#include <QRectF>
#include <QVariantMap>

// Three-column flow diagram (apps -> routes -> destinations). Lays the nodes out, exposes their
// rectangles to QML (which draws the node cards) and draws the curved edges itself.
class FlowGraph : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList nodes READ nodes WRITE setNodes NOTIFY nodesChanged)
    Q_PROPERTY(QVariantList edges READ edges WRITE setEdges NOTIFY edgesChanged)
    Q_PROPERTY(QString hovered READ hovered WRITE setHovered NOTIFY hoveredChanged)
    Q_PROPERTY(QVariantMap layout READ layout NOTIFY layoutChanged)
    Q_PROPERTY(QColor lineColor MEMBER m_line NOTIFY styleChanged)
    Q_PROPERTY(QColor activeColor MEMBER m_active NOTIFY styleChanged)
    Q_PROPERTY(qreal topInset MEMBER m_top NOTIFY styleChanged)
    Q_PROPERTY(QSizeF appSize MEMBER m_appSize NOTIFY styleChanged)
    Q_PROPERTY(QSizeF routeSize MEMBER m_routeSize NOTIFY styleChanged)
    Q_PROPERTY(QSizeF destSize MEMBER m_destSize NOTIFY styleChanged)

public:
    explicit FlowGraph(QQuickItem *parent = nullptr);

    QVariantList nodes() const { return m_nodes; }
    void setNodes(const QVariantList &n);
    QVariantList edges() const { return m_edges; }
    void setEdges(const QVariantList &e);
    QString hovered() const { return m_hovered; }
    void setHovered(const QString &h);
    QVariantMap layout() const { return m_layout; }

signals:
    void nodesChanged();
    void edgesChanged();
    void hoveredChanged();
    void layoutChanged();
    void styleChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    void relayout();

    QVariantList m_nodes, m_edges;
    QString m_hovered;
    QVariantMap m_layout;
    QHash<QString, QRectF> m_rects;
    QColor m_line{0, 0, 0, 60};
    QColor m_active{0x34, 0xc7, 0x59};
    qreal m_top = 40;
    QSizeF m_appSize{200, 48}, m_routeSize{132, 26}, m_destSize{236, 52};
};
