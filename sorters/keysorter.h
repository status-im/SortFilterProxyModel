#ifndef KEYSORTER_H
#define KEYSORTER_H

#include "sorter.h"
#include "rowexpression.h"
#include <QQmlScriptString>

namespace qqsfpm {

class QQmlSortFilterProxyModel;
class SortKey;

class KeySorter : public Sorter
{
    Q_OBJECT
    Q_PROPERTY(QQmlScriptString key READ key WRITE setKey NOTIFY keyChanged)

public:
    using Sorter::Sorter;

    const QQmlScriptString& key() const;
    void setKey(const QQmlScriptString& scriptString);

    void proxyModelCompleted(const QQmlSortFilterProxyModel& proxyModel) override;

Q_SIGNALS:
    void keyChanged();

protected:
    int compare(const QModelIndex& sourceLeft, const QModelIndex& sourceRight, const QQmlSortFilterProxyModel& proxyModel) const override;

private:
    SortKey readKey(const QModelIndex& sourceIndex, const QQmlSortFilterProxyModel& proxyModel) const;

    QQmlScriptString m_scriptString;
    mutable RowExpression m_expression{this, RowExpression::Model, [this] { invalidate(); }};
};

}

#endif // KEYSORTER_H
