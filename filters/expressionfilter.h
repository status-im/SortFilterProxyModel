#ifndef EXPRESSIONFILTER_H
#define EXPRESSIONFILTER_H

#include "filter.h"
#include "rowexpression.h"
#include <QQmlScriptString>

namespace qqsfpm {

class ExpressionFilter : public Filter
{
    Q_OBJECT
    Q_PROPERTY(QQmlScriptString expression READ expression WRITE setExpression NOTIFY expressionChanged)

public:
    using Filter::Filter;

    const QQmlScriptString& expression() const;
    void setExpression(const QQmlScriptString& scriptString);

    void proxyModelCompleted(const QQmlSortFilterProxyModel& proxyModel) override;

protected:
    bool filterRow(const QModelIndex& sourceIndex, const QQmlSortFilterProxyModel& proxyModel) const override;

Q_SIGNALS:
    void expressionChanged();

private:
    QQmlScriptString m_scriptString;
    mutable RowExpression m_expression{this, RowExpression::Model, [this] { invalidate(); }};
};

}

#endif // EXPRESSIONFILTER_H
