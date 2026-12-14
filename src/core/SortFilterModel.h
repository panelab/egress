#pragma once

#include <QQmlEngine>
#include <QSortFilterProxyModel>

class RowModel;

// Sorted, text-filtered view over a RowModel, driven from QML by role names.
class SortFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY sortChanged)
    Q_PROPERTY(bool descending READ descending WRITE setDescending NOTIFY sortChanged)
    Q_PROPERTY(bool hideLocal READ hideLocal WRITE setHideLocal NOTIFY hideLocalChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    SortFilterModel(RowModel *source, const QList<QByteArray> &searchRoles, QObject *parent = nullptr);

    QString filterText() const { return m_text; }
    void setFilterText(const QString &t);
    QString sortBy() const { return m_sortBy; }
    void setSortBy(const QString &role);
    bool descending() const { return m_desc; }
    void setDescending(bool d);
    bool hideLocal() const { return m_hideLocal; }
    void setHideLocal(bool h);
    int count() const { return rowCount(); }

signals:
    void filterTextChanged();
    void sortChanged();
    void hideLocalChanged();
    void countChanged();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    void resort();

    RowModel *m_source;
    QList<int> m_searchRoles;
    int m_scopeRole = -1;
    QString m_text;
    QString m_sortBy;
    bool m_desc = false;
    bool m_hideLocal = false;
};
