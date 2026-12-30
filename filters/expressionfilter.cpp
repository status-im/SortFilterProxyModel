#include "expressionfilter.h"
#include "qqmlsortfilterproxymodel.h"

namespace qqsfpm {

/*!
    \qmltype ExpressionFilter
    \inherits Filter
    \inqmlmodule SortFilterProxyModel
    \ingroup Filters
    \brief Filters row with a custom filtering.

    An ExpressionFilter is a \l Filter allowing to implement custom filtering based on a javascript expression.
*/

/*!
    \qmlproperty expression ExpressionFilter::expression

    An expression to implement custom filtering, it must evaluate to a boolean.
    It has the same syntax as a \l {https://doc.qt.io/qt-6/qtqml-syntax-propertybinding.html} {Property Binding} except it will be evaluated for each of the source model's rows.
    Rows that have their expression evaluating to \c true will be accepted by the model.
    Data for each row is exposed like for a delegate of a QML View.

    A role is read from the source model when the expression uses it. The \c model object is only valid while the expression is evaluated: to keep the data of a row, copy the values, not the object.

    This expression is reevaluated for a row every time its model data changes.
    When an external property (not \c index or in \c model) the expression depends on changes, the expression is reevaluated for every row of the source model.
    To capture the properties the expression depends on, the expression is also executed with invalid data, first and after every change of these properties, and each property access is detected by the QML engine.
    This means that if a property is not accessed because of a condition on the data of the row, it might not be captured and the expression won't be reevaluated when this property changes.

    A workaround to this problem is to access such properties unconditionally at the beginning of the expression.
*/
const QQmlScriptString& ExpressionFilter::expression() const
{
    return m_scriptString;
}

void ExpressionFilter::setExpression(const QQmlScriptString& scriptString)
{
    if (m_scriptString == scriptString)
        return;

    m_scriptString = scriptString;
    m_expression.setScript(scriptString);

    Q_EMIT expressionChanged();
    invalidate();
}

void ExpressionFilter::proxyModelCompleted(const QQmlSortFilterProxyModel& proxyModel)
{
    m_expression.setRoles(proxyModel.roleNames());
}

bool ExpressionFilter::filterRow(const QModelIndex& sourceIndex, const QQmlSortFilterProxyModel& proxyModel) const
{
    if (m_scriptString.isEmpty())
        return true;
    ExpressionRow row{proxyModel, sourceIndex};
    return m_expression.evaluateBool(true, row);
}

}
