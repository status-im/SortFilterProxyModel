#include "keysorter.h"
#include "sortkeys.h"

#include <QDateTime>

#include <cmath>
#include <utility>
#include <variant>

namespace qqsfpm {

// The value of the key expression. Every two keys can be compared, whatever the expression returned,
// because std::stable_sort needs a consistent order.
class SortKey
{
public:
    struct Missing {};

    SortKey(Missing missing) : m_value(missing) {}
    SortKey(double number) : m_value(number) {} // also for dates and booleans, never NaN
    SortKey(QString text) : m_value(std::move(text)) {}

    static int compare(const SortKey& left, const SortKey& right)
    {
        if (left.m_value.index() != right.m_value.index())
            return left.m_value.index() < right.m_value.index() ? -1 : 1;
        if (const double* number = std::get_if<double>(&left.m_value)) {
            const double other = *std::get_if<double>(&right.m_value);
            return *number < other ? -1 : *number > other ? 1 : 0;
        }
        if (const QString* text = std::get_if<QString>(&left.m_value))
            return text->compare(*std::get_if<QString>(&right.m_value));
        return 0;
    }

private:
    std::variant<double, QString, Missing> m_value; // in the order of sorting
};

/*!
    \qmltype KeySorter
    \inherits Sorter
    \inqmlmodule SortFilterProxyModel
    \ingroup Sorters
    \brief Sorts rows by a value computed with a javascript expression.

    A KeySorter is a \l Sorter that computes one value for each row, the key, and sorts the rows by it:

    \code
    SortFilterProxyModel {
        sourceModel: contactsModel
        sorters: KeySorter { key: (model.nickname || model.name).toLowerCase() }
    }
    \endcode

    The expression is evaluated once for each row, not for each pair of compared rows. This makes KeySorter much faster than \l ExpressionSorter, which is only needed when the order can't be expressed with a value for each row. To sort by the value of a role, without an expression, use \l RoleSorter or \l StringSorter, which are faster still.

    To sort by several values, use several sorters. Each can have its own \l {Sorter::}{sortOrder}:

    \code
    sorters: [
        KeySorter { key: model.lastMessage ? model.lastMessage.timestamp : 0; sortOrder: Qt.DescendingOrder },
        KeySorter { key: model.name.trim() }
    ]
    \endcode
*/

/*!
    \qmlproperty expression KeySorter::key

    An expression that gives the value to sort a row by: a number, a string, a date or a bool (\c false is before \c true).
    It has the same syntax as a \l {https://doc.qt.io/qt-6/qtqml-syntax-propertybinding.html} {Property Binding}, except that it will be evaluated for each of the source model's rows.
    Data for the row is exposed like in \l {ExpressionFilter::}{expression} of ExpressionFilter: as properties of \c model, for example \c model.name, or directly by the names of the roles. The \c index of the row is available too.

    Strings are compared by the numeric values of their characters, so upper case letters are before lower case ones. Use \c toLowerCase() to ignore case.

    The keys should have the same type in all rows. Otherwise numbers, dates and bools are before strings. Rows without a key (\c undefined, \c null, \c NaN, or an error in the expression) are last, or first in descending order. Rows with equal keys are sorted by the next sorter.

    The expression should depend only on the row and on properties: it is not evaluated for a comparison when the key is already known.

    A role is read from the source model when the expression uses it. The \c model object is only valid while the expression is evaluated: to keep the data of a row, copy the values, not the object.

    This expression is reevaluated for a row every time its model data changes.
    When an external property (not \c index or in \c model) the expression depends on changes, the expression is reevaluated for every row of the source model.
    To capture the properties the expression depends on, the expression is also executed with invalid data, first and after every change of these properties, and each property access is detected by the QML engine.
    This means that if a property is not accessed because of a condition on the data of the row, it might not be captured and the expression won't be reevaluated when this property changes.

    A workaround to this problem is to access such properties unconditionally at the beginning of the expression.
*/
const QQmlScriptString& KeySorter::key() const
{
    return m_scriptString;
}

void KeySorter::setKey(const QQmlScriptString& scriptString)
{
    if (m_scriptString == scriptString)
        return;

    m_scriptString = scriptString;
    m_expression.setScript(scriptString);

    Q_EMIT keyChanged();
    invalidate();
}

void KeySorter::proxyModelCompleted(const QQmlSortFilterProxyModel& proxyModel)
{
    m_expression.setRoles(proxyModel.roleNames());
}

int KeySorter::compare(const QModelIndex& sourceLeft, const QModelIndex& sourceRight, const QQmlSortFilterProxyModel& proxyModel) const
{
    return compareByKey<SortKey>(this, sourceLeft, sourceRight, proxyModel,
        [&] (const QModelIndex& sourceIndex) { return readKey(sourceIndex, proxyModel); }, &SortKey::compare);
}

SortKey KeySorter::readKey(const QModelIndex& sourceIndex, const QQmlSortFilterProxyModel& proxyModel) const
{
    ExpressionRow row{proxyModel, sourceIndex};
    const auto result = m_expression.evaluate(row);
    if (!result || !result->isValid() || result->isNull())
        return SortKey::Missing();

    switch (result->typeId()) {
    case QMetaType::QString:
    case QMetaType::QUrl:
        return result->toString();
    case QMetaType::QDateTime: {
        const QDateTime dateTime = result->toDateTime();
        if (!dateTime.isValid())
            return SortKey::Missing();
        return double(dateTime.toMSecsSinceEpoch());
    }
    case QMetaType::Bool:
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Double: {
        const double number = result->toDouble();
        if (std::isnan(number))
            return SortKey::Missing();
        return number;
    }
    default:
        m_expression.warnAboutResult("a number or a string");
        return SortKey::Missing();
    }
}

}
