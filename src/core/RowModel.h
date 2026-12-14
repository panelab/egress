#pragma once

#include <QAbstractListModel>
#include <QQmlEngine>

// A list model fed with full snapshots that applies them as a keyed diff: removed rows are
// removed in contiguous ranges, changed rows emit dataChanged with only the roles that changed,
// new rows are appended. Delegates of unchanged rows are never touched.
// Column 0 of every row is the stable key.
class RowModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    using Row = QVariantList;

    explicit RowModel(const QList<QByteArray> &roles, QObject *parent = nullptr);

    void apply(const QList<Row> &rows);
    int role(const QByteArray &name) const;

    int count() const { return int(m_rows.size()); }
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void countChanged();

private:
    QString keyOf(const Row &r) const { return r.value(0).toString(); }

    QList<QByteArray> m_names;
    QList<Row> m_rows;
    QHash<QString, int> m_index;
};
