#include "rolesorter.h"
#include "sortkeys.h"

#include "qvariantlessthan.h"

namespace qqsfpm {

/*!
    \qmltype RoleSorter
    \inherits Sorter
    \inqmlmodule SortFilterProxyModel
    \ingroup Sorters
    \brief Sorts rows based on a source model role.

    A RoleSorter is a simple \l Sorter that sorts rows based on a source model role.

    In the following example, rows with be sorted by their \c lastName role :
    \code
    SortFilterProxyModel {
       sourceModel: contactModel
       sorters: RoleSorter { roleName: "lastName" }
    }
    \endcode
*/

/*!
    \qmlproperty string RoleSorter::roleName

    This property holds the role name that the sorter is using to query the source model's data when sorting items.
*/
const QString& RoleSorter::roleName() const
{
    return m_roleName;
}

void RoleSorter::setRoleName(const QString& roleName)
{
    if (m_roleName == roleName)
        return;

    m_roleName = roleName;
    Q_EMIT roleNameChanged();
    invalidate();
}

QVariant RoleSorter::sourceData(const QModelIndex& sourceIndex, const QQmlSortFilterProxyModel& proxyModel) const
{
    const int role = proxyModel.roleForName(m_roleName);
    return role == -1 ? QVariant() : proxyModel.sourceData(sourceIndex, role);
}

int RoleSorter::compare(const QModelIndex &sourceLeft, const QModelIndex& sourceRight, const QQmlSortFilterProxyModel& proxyModel) const
{
    return compareByKey<QVariant>(this, sourceLeft, sourceRight, proxyModel,
        [&] (const QModelIndex& sourceIndex) { return sourceData(sourceIndex, proxyModel); },
        [] (const QVariant& left, const QVariant& right) {
            return qqsfpm::lessThan(left, right) ? -1 : qqsfpm::lessThan(right, left) ? 1 : 0;
        });
}

}
