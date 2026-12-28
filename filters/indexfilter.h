#ifndef INDEXFILTER_H
#define INDEXFILTER_H

#include "filter.h"
#include <QAbstractItemModel>
#include <QPointer>
#include <QVariant>

namespace qqsfpm {

class IndexFilter: public Filter {
    Q_OBJECT
    Q_PROPERTY(QVariant minimumIndex READ minimumIndex WRITE setMinimumIndex NOTIFY minimumIndexChanged)
    Q_PROPERTY(QVariant maximumIndex READ maximumIndex WRITE setMaximumIndex NOTIFY maximumIndexChanged)

public:
    using Filter::Filter;

    const QVariant& minimumIndex() const;
    void setMinimumIndex(const QVariant& minimumIndex);

    const QVariant& maximumIndex() const;
    void setMaximumIndex(const QVariant& maximumIndex);

    Q_INVOKABLE void setRange(QVariant minimumIndex, QVariant maximumIndex);

protected:
    bool filterRow(const QModelIndex& sourceIndex, const QQmlSortFilterProxyModel& proxyModel) const override;

Q_SIGNALS:
    void minimumIndexChanged();
    void maximumIndexChanged();

private:
    void watchRowChanges(QAbstractItemModel* sourceModel);
    bool dependsOnRowsFrom(int firstRow) const;

    QVariant m_minimumIndex;
    QVariant m_maximumIndex;
    QPointer<QAbstractItemModel> m_sourceModel;
    QObject* m_rowChangesContext = nullptr;
    bool m_rowsChanging = false;
    bool m_invalidateAfterRowChanges = false;
};

}

#endif // INDEXFILTER_H
