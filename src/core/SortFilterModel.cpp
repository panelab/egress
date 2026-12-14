#include "SortFilterModel.h"
#include "RowModel.h"

// Qt 6.10 replaced invalidateRowsFilter() with begin/endFilterChange().
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
#define FILTER_BEGIN() beginFilterChange()
#define FILTER_END() endFilterChange(QSortFilterProxyModel::Direction::Rows)
#else
#define FILTER_BEGIN() ((void)0)
#define FILTER_END() invalidateRowsFilter()
#endif

SortFilterModel::SortFilterModel(RowModel *source, const QList<QByteArray> &searchRoles, QObject *parent)
    : QSortFilterProxyModel(parent), m_source(source)
{
    setSourceModel(source);
    setDynamicSortFilter(true);
    setSortCaseSensitivity(Qt::CaseInsensitive);
    for (const QByteArray &r : searchRoles)
        if (const int id = source->role(r); id >= 0)
            m_searchRoles.append(id);
    m_scopeRole = source->role("scope");

    for (auto sig : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved})
        connect(this, sig, this, &SortFilterModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &SortFilterModel::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &SortFilterModel::countChanged);
}

void SortFilterModel::setFilterText(const QString &t)
{
    if (t == m_text)
        return;
    FILTER_BEGIN();
    m_text = t;
    FILTER_END();
    emit filterTextChanged();
}

void SortFilterModel::setHideLocal(bool h)
{
    if (h == m_hideLocal)
        return;
    FILTER_BEGIN();
    m_hideLocal = h;
    FILTER_END();
    emit hideLocalChanged();
}

void SortFilterModel::setSortBy(const QString &role)
{
    if (role == m_sortBy)
        return;
    m_sortBy = role;
    resort();
}

void SortFilterModel::setDescending(bool d)
{
    if (d == m_desc)
        return;
    m_desc = d;
    resort();
}

void SortFilterModel::resort()
{
    const int id = m_source->role(m_sortBy.toUtf8());
    if (id < 0)
        return;
    setSortRole(id);
    sort(0, m_desc ? Qt::DescendingOrder : Qt::AscendingOrder);
    emit sortChanged();
}

bool SortFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex &) const
{
    const QModelIndex idx = m_source->index(sourceRow);
    if (m_hideLocal && m_scopeRole >= 0) {
        const QString scope = idx.data(m_scopeRole).toString();
        if (scope == QLatin1String("listen") || scope == QLatin1String("loopback"))
            return false;
    }
    if (m_text.isEmpty())
        return true;
    for (int r : m_searchRoles)
        if (idx.data(r).toString().contains(m_text, Qt::CaseInsensitive))
            return true;
    return false;
}
