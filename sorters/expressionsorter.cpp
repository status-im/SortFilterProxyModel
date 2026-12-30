#include "expressionsorter.h"
#include "qqmlsortfilterproxymodel.h"

namespace qqsfpm {

/*!
    \qmltype ExpressionSorter
    \inherits Sorter
    \inqmlmodule SortFilterProxyModel
    \ingroup Sorters
    \brief Sorts row with a custom javascript expression.

    An ExpressionSorter is a \l Sorter allowing to implement custom sorting based on a javascript expression.

    The expression is evaluated for each comparison of two rows. When the rows can be sorted by a value computed for each of them, \l KeySorter is much faster.
*/

/*!
    \qmlproperty expression ExpressionSorter::expression

    An expression to implement custom sorting. It must evaluate to a bool.
    It has the same syntax as a \l {https://doc.qt.io/qt-6/qtqml-syntax-propertybinding.html} {Property Binding}, except that it will be evaluated for each of the source model's rows.
    Model data is accessible for both rows with the \c modelLeft, and \c modelRight properties:

    \code
    sorters: ExpressionSorter {
        expression: {
            return modelLeft.someRole < modelRight.someRole;
        }
    }
    \endcode

    The \c index of the row is also available through \c modelLeft and \c modelRight.

    The expression should return \c true if the value of the left item is less than the value of the right item, otherwise returns false. A number like the one returned by a compare function of \c Array.sort() is not supported.

    A role is read from the source model when the expression uses it. The \c modelLeft and \c modelRight objects are only valid while the expression is evaluated: to keep the data of a row, copy the values, not the object.

    This expression is reevaluated for a row every time its model data changes.
    When an external property (not \c index* or in \c model*) the expression depends on changes, the expression is reevaluated for every row of the source model.
    To capture the properties the expression depends on, the expression is also executed with invalid data, first and after every change of these properties, and each property access is detected by the QML engine.
    This means that if a property is not accessed because of a condition on the data of the row, it might not be captured and the expression won't be reevaluated when this property changes.

    A workaround to this problem is to access such properties unconditionally at the beginning of the expression.
*/
const QQmlScriptString& ExpressionSorter::expression() const
{
    return m_scriptString;
}

void ExpressionSorter::setExpression(const QQmlScriptString& scriptString)
{
    if (m_scriptString == scriptString)
        return;

    m_scriptString = scriptString;
    m_expression.setScript(scriptString);

    Q_EMIT expressionChanged();
    invalidate();
}

void ExpressionSorter::proxyModelCompleted(const QQmlSortFilterProxyModel& proxyModel)
{
    m_expression.setRoles(proxyModel.roleNames());
}

int ExpressionSorter::compare(const QModelIndex& sourceLeft, const QModelIndex& sourceRight, const QQmlSortFilterProxyModel& proxyModel) const
{
    if (m_scriptString.isEmpty())
        return 0;
    ExpressionRow left{proxyModel, sourceLeft};
    ExpressionRow right{proxyModel, sourceRight};
    if (m_expression.evaluateBool(false, left, &right))
        return -1;
    if (m_expression.evaluateBool(false, right, &left))
        return 1;
    return 0;
}

}
