#ifndef EXPRESSIONSORTER_H
#define EXPRESSIONSORTER_H

#include "sorter.h"
#include "rowexpression.h"
#include <QQmlScriptString>

namespace qqsfpm {

class QQmlSortFilterProxyModel;

class ExpressionSorter : public Sorter
{
    Q_OBJECT
    Q_PROPERTY(QQmlScriptString expression READ expression WRITE setExpression NOTIFY expressionChanged)

public:
    using Sorter::Sorter;

    const QQmlScriptString& expression() const;
    void setExpression(const QQmlScriptString& scriptString);

    void proxyModelCompleted(const QQmlSortFilterProxyModel& proxyModel) override;

Q_SIGNALS:
    void expressionChanged();

protected:
    int compare(const QModelIndex& sourceLeft, const QModelIndex& sourceRight, const QQmlSortFilterProxyModel& proxyModel) const override;

private:
    QQmlScriptString m_scriptString;
    mutable RowExpression m_expression{this, RowExpression::ModelLeftAndRight, [this] { invalidate(); }};
};

}

#endif // EXPRESSIONSORTER_H
