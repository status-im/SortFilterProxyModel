#include "expressionrole.h"
#include "qqmlsortfilterproxymodel.h"

namespace qqsfpm {

/*!
    \qmltype ExpressionRole
    \inherits SingleRole
    \inqmlmodule SortFilterProxyModel
    \ingroup ProxyRoles
    \brief A custom role computed from a javascript expression.

    An ExpressionRole is a \l ProxyRole allowing to implement a custom role based on a javascript expression.

    In the following example, the \c c role is computed by adding the \c a role and \c b role of the model :
    \code
    SortFilterProxyModel {
       sourceModel: numberModel
       proxyRoles: ExpressionRole {
           name: "c"
           expression: model.a + model.b
      }
    }
    \endcode
*/

/*!
    \qmlproperty expression ExpressionRole::expression

    An expression to implement a custom role.
    It has the same syntax as a \l {https://doc.qt.io/qt-6/qtqml-syntax-propertybinding.html} {Property Binding} except it will be evaluated for each of the source model's rows.
    The data for this role will be the retuned valued of the expression.
    Data for each row is exposed like for a delegate of a QML View.

    A role is read from the source model when the expression uses it. The \c model object is only valid while the expression is evaluated: to keep the data of a row, copy the values, not the object.

    This expression is reevaluated for a row every time its model data changes.
    When an external property (not \c index or in \c model) the expression depends on changes, the expression is reevaluated for every row of the source model.
    To capture the properties the expression depends on, the expression is also executed with invalid data, first and after every change of these properties, and each property access is detected by the QML engine.
    This means that if a property is not accessed because of a condition on the data of the row, it might not be captured and the expression won't be reevaluated when this property changes.

    A workaround to this problem is to access such properties unconditionally at the beginning of the expression.
*/
const QQmlScriptString& ExpressionRole::expression() const
{
    return m_scriptString;
}

void ExpressionRole::setExpression(const QQmlScriptString& scriptString)
{
    if (m_scriptString == scriptString)
        return;

    m_scriptString = scriptString;
    m_expression.setScript(scriptString);

    Q_EMIT expressionChanged();
    invalidate();
}

void ExpressionRole::proxyModelCompleted(const QQmlSortFilterProxyModel& proxyModel)
{
    m_expression.setRoles(proxyModel.roleNames());
}

QVariant ExpressionRole::data(const QModelIndex& sourceIndex, const QQmlSortFilterProxyModel& proxyModel)
{
    if (m_scriptString.isEmpty())
        return {};
    ExpressionRow row{proxyModel, sourceIndex};
    return m_expression.evaluate(row).value_or(true);
}

}
