#pragma once

#include <QColor>
#include <QQuickItem>
#include <QVariantMap>

// Dotted equirectangular world map with arcs from the user's exit country to every destination
// country. Land dots are built once per size; arcs whenever the data changes. QML places labels
// with project().
class WorldMap : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList countries READ countries WRITE setCountries NOTIFY countriesChanged)
    Q_PROPERTY(QVariantMap origin READ origin WRITE setOrigin NOTIFY originChanged)
    Q_PROPERTY(QString hovered READ hovered WRITE setHovered NOTIFY hoveredChanged)
    Q_PROPERTY(QRectF mapRect READ mapRect NOTIFY mapRectChanged)
    Q_PROPERTY(QColor dotColor MEMBER m_dot NOTIFY styleChanged)
    Q_PROPERTY(QColor arcColor MEMBER m_arc NOTIFY styleChanged)
    Q_PROPERTY(QColor idleColor MEMBER m_idle NOTIFY styleChanged)

public:
    explicit WorldMap(QQuickItem *parent = nullptr);

    QVariantList countries() const { return m_countries; }
    void setCountries(const QVariantList &c);
    QVariantMap origin() const { return m_origin; }
    void setOrigin(const QVariantMap &o);
    QString hovered() const { return m_hovered; }
    void setHovered(const QString &h);
    QRectF mapRect() const { return m_map; }

    Q_INVOKABLE QPointF project(qreal lat, qreal lon) const;

signals:
    void countriesChanged();
    void originChanged();
    void hoveredChanged();
    void mapRectChanged();
    void styleChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    QVariantList m_countries;
    QVariantMap m_origin;
    QString m_hovered;
    QRectF m_map;
    bool m_dotsDirty = true;
    QColor m_dot{0, 0, 0, 40};
    QColor m_arc{0x0a, 0x84, 0xff};
    QColor m_idle{0, 0, 0, 70};
};
