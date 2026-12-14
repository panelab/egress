#include "RowModel.h"

#include <QSet>

RowModel::RowModel(const QList<QByteArray> &roles, QObject *parent)
    : QAbstractListModel(parent), m_names(roles)
{
}

int RowModel::role(const QByteArray &name) const
{
    const int i = int(m_names.indexOf(name));
    return i < 0 ? -1 : Qt::UserRole + 1 + i;
}

int RowModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant RowModel::data(const QModelIndex &index, int role) const
{
    const int col = role - Qt::UserRole - 1;
    if (!index.isValid() || index.row() >= m_rows.size() || col < 0 || col >= m_names.size())
        return {};
    return m_rows[index.row()].value(col);
}

QHash<int, QByteArray> RowModel::roleNames() const
{
    QHash<int, QByteArray> h;
    for (int i = 0; i < m_names.size(); ++i)
        h.insert(Qt::UserRole + 1 + i, m_names[i]);
    return h;
}

void RowModel::apply(const QList<Row> &rows)
{
    const int before = int(m_rows.size());

    QSet<QString> incoming;
    incoming.reserve(rows.size());
    for (const Row &r : rows)
        incoming.insert(keyOf(r));

    // 1. Removals, back to front, as contiguous ranges.
    for (int i = int(m_rows.size()) - 1; i >= 0; --i) {
        if (incoming.contains(keyOf(m_rows[i])))
            continue;
        const int last = i;
        while (i > 0 && !incoming.contains(keyOf(m_rows[i - 1])))
            --i;
        beginRemoveRows({}, i, last);
        m_rows.remove(i, last - i + 1);
        endRemoveRows();
    }
    m_index.clear();
    for (int i = 0; i < m_rows.size(); ++i)
        m_index.insert(keyOf(m_rows[i]), i);

    // 2. Updates with exact roles; collect additions.
    QList<Row> added;
    QList<int> roles;
    for (const Row &r : rows) {
        const auto it = m_index.constFind(keyOf(r));
        if (it == m_index.cend()) {
            added.append(r);
            continue;
        }
        Row &cur = m_rows[*it];
        roles.clear();
        for (int c = 1; c < r.size(); ++c)
            if (c >= cur.size() || cur[c] != r[c])
                roles.append(Qt::UserRole + 1 + c);
        if (!roles.isEmpty()) {
            cur = r;
            const QModelIndex idx = index(*it);
            emit dataChanged(idx, idx, roles);
        }
    }

    // 3. Appends.
    if (!added.isEmpty()) {
        const int first = int(m_rows.size());
        beginInsertRows({}, first, first + int(added.size()) - 1);
        for (const Row &r : added) {
            m_index.insert(keyOf(r), int(m_rows.size()));
            m_rows.append(r);
        }
        endInsertRows();
    }

    if (m_rows.size() != before)
        emit countChanged();
}
