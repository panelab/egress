#pragma once

#include <QColor>
#include <QQuickItem>
#include <QVariantMap>

// Tailnet diagram: this device in the middle, peers on an ellipse around it, DERP relays on an
// inner ring between the device and the peers they relay. Lays out node rectangles for QML
// (which draws the node cards) and draws the links itself.
class Topology : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList nodes READ nodes WRITE setNodes NOTIFY nodesChanged)
    Q_PROPERTY(QString hovered READ hovered WRITE setHovered NOTIFY hoveredChanged)
    Q_PROPERTY(QVariantMap layout READ layout NOTIFY layoutChanged)
    Q_PROPERTY(QColor directColor MEMBER m_direct NOTIFY styleChanged)
    Q_PROPERTY(QColor relayColor MEMBER m_relay NOTIFY styleChanged)
    Q_PROPERTY(QColor idleColor MEMBER m_idle NOTIFY styleChanged)
    Q_PROPERTY(QSizeF selfSize MEMBER m_selfSize NOTIFY styleChanged)
    Q_PROPERTY(QSizeF peerSize MEMBER m_peerSize NOTIFY styleChanged)
    Q_PROPERTY(QSizeF derpSize MEMBER m_derpSize NOTIFY styleChanged)

public:
    explicit Topology(QQuickItem *parent = nullptr);

    QVariantList nodes() const { return m_nodes; }
    void setNodes(const QVariantList &n);
    QString hovered() const { return m_hovered; }
    void setHovered(const QString &h);
    QVariantMap layout() const { return m_layout; }

signals:
    void nodesChanged();
    void hoveredChanged();
    void layoutChanged();
    void styleChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    void relayout();

    QVariantList m_nodes;
    QString m_hovered;
    QVariantMap m_layout;
    QHash<QString, QRectF> m_rects;
    QColor m_direct{0x34, 0xc7, 0x59}, m_relay{0xff, 0x9f, 0x0a}, m_idle{0, 0, 0, 50};
    QSizeF m_selfSize{176, 52}, m_peerSize{168, 48}, m_derpSize{96, 24};
};
