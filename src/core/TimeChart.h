#pragma once

#include <QColor>
#include <QQuickItem>

// Timeline bars: download grows up from the middle line, upload grows down. Bars outside the
// selection dim; the hovered bar is drawn at full strength. One geometry node, rebuilt only
// when data, size or highlight changes.
class TimeChart : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QList<qreal> rx MEMBER m_rx NOTIFY dataChanged)
    Q_PROPERTY(QList<qreal> tx MEMBER m_tx NOTIFY dataChanged)
    Q_PROPERTY(int selFrom MEMBER m_selFrom NOTIFY dataChanged)
    Q_PROPERTY(int selTo MEMBER m_selTo NOTIFY dataChanged)
    Q_PROPERTY(int hoverIndex MEMBER m_hover NOTIFY dataChanged)
    Q_PROPERTY(QColor rxColor MEMBER m_rxColor NOTIFY dataChanged)
    Q_PROPERTY(QColor txColor MEMBER m_txColor NOTIFY dataChanged)
    Q_PROPERTY(QColor trackColor MEMBER m_track NOTIFY dataChanged)
    Q_PROPERTY(qreal peak READ peak NOTIFY peakChanged)

public:
    explicit TimeChart(QQuickItem *parent = nullptr);
    qreal peak() const { return m_peak; }
    Q_INVOKABLE int indexAt(qreal x) const;

signals:
    void dataChanged();
    void peakChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;

private:
    QList<qreal> m_rx, m_tx;
    int m_selFrom = -1, m_selTo = -1, m_hover = -1;
    QColor m_rxColor{0x0a, 0x84, 0xff}, m_txColor{0xbf, 0x5a, 0xf2}, m_track{128, 128, 128, 40};
    qreal m_peak = 0;
};
