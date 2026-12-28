#include "indexfilter.h"
#include "qqmlsortfilterproxymodel.h"
#include <optional>
#include <utility>

namespace qqsfpm {

namespace {

std::optional<int> toBound(const QVariant& index)
{
    bool isValid;
    const int bound = index.toInt(&isValid);
    return isValid ? std::optional(bound) : std::nullopt;
}

}

/*!
    \qmltype IndexFilter
    \inherits Filter
    \inqmlmodule SortFilterProxyModel
    \ingroup Filters
    \brief Filters rows based on their source index.

    An IndexFilter is a filter allowing contents to be filtered based on their source model index.

    In the following example, only the first row of the source model will be accepted:
    \code
    SortFilterProxyModel {
       sourceModel: contactModel
       filters: IndexFilter {
           maximumIndex: 0
       }
    }
    \endcode

    The index is the one in the source model, before any filtering and sorting. When rows are added to or removed from
    the source model, the filter is applied again to the new indexes.

    \note When the source model moves rows or changes its layout, the rows accepted by this filter can change
    while the SortFilterProxyModel itself emits \c layoutChanged. The number of its rows can change as well if there
    are other filters.
*/

/*!
    \qmlproperty int IndexFilter::minimumIndex

    This property holds the minimumIndex of the filter.
    Rows with a source index lower than \c minimumIndex will be rejected.

    If \c minimumIndex is negative, it is counted from the end of the source model, meaning that :
    \code
    minimumIndex: -1
    \endcode
    is equivalent to :
    \code
    minimumIndex: sourceModel.count - 1
    \endcode
    By default, no value is set.
*/
const QVariant& IndexFilter::minimumIndex() const
{
    return m_minimumIndex;
}

void IndexFilter::setMinimumIndex(const QVariant& minimumIndex)
{
    setRange(minimumIndex, m_maximumIndex);
}

/*!
    \qmlproperty int IndexFilter::maximumIndex

    This property holds the maximumIndex of the filter.
    Rows with a source index higher than \c maximumIndex will be rejected.

    If \c maximumIndex is negative, it is counted from the end of the source model, meaning that:
    \code
    maximumIndex: -1
    \endcode
    is equivalent to :
    \code
    maximumIndex: sourceModel.count - 1
    \endcode
    By default, no value is set.
*/
const QVariant& IndexFilter::maximumIndex() const
{
    return m_maximumIndex;
}

void IndexFilter::setMaximumIndex(const QVariant& maximumIndex)
{
    setRange(m_minimumIndex, maximumIndex);
}

/*!
    \qmlmethod void IndexFilter::setRange(int minimumIndex, int maximumIndex)

    Sets both properties at once, to \a minimumIndex and \a maximumIndex.

    The rows are filtered only once, while setting the properties one after another filters them twice and
    can accept additional rows in between.
*/
// The arguments are copies, because the getters return references to the members changed here
void IndexFilter::setRange(QVariant minimumIndex, QVariant maximumIndex)
{
    const bool minimumChanges = m_minimumIndex != minimumIndex;
    const bool maximumChanges = m_maximumIndex != maximumIndex;
    if (!minimumChanges && !maximumChanges)
        return;

    m_minimumIndex = std::move(minimumIndex);
    m_maximumIndex = std::move(maximumIndex);
    if (minimumChanges)
        Q_EMIT minimumIndexChanged();
    if (maximumChanges)
        Q_EMIT maximumIndexChanged();

    if (m_rowsChanging)
        m_invalidateAfterRowChanges = true;
    else
        invalidate();
}

bool IndexFilter::filterRow(const QModelIndex& sourceIndex, const QQmlSortFilterProxyModel& proxyModel) const
{
    // Done here, because it works the same way for a filter of the proxy and for one nested in
    // another filter, a sorter or a proxy role
    if (m_sourceModel != proxyModel.sourceModel())
        const_cast<IndexFilter*>(this)->watchRowChanges(proxyModel.sourceModel());

    const int rowCount = proxyModel.sourceModel()->rowCount();
    const auto fromStart = [rowCount] (int bound) { return bound < 0 ? rowCount + bound : bound; };
    const auto minimum = toBound(m_minimumIndex);
    const auto maximum = toBound(m_maximumIndex);
    return (!minimum || sourceIndex.row() >= fromStart(*minimum))
        && (!maximum || sourceIndex.row() <= fromStart(*maximum));
}

// The proxy filters only the added rows, but the rows after an added or removed one change their
// index, and negative bounds depend on the number of rows. So all rows are filtered again, at the
// very end of the change:
// - the proxy has to be up to date by then, and it may be notified after other handlers,
// - a handler can move the bounds together with the rows. Filtering before or between these two
//   would remove rows and add them again.
void IndexFilter::watchRowChanges(QAbstractItemModel* sourceModel)
{
    delete m_rowChangesContext;
    m_rowChangesContext = new QObject(this);
    m_sourceModel = sourceModel;
    m_rowsChanging = false;
    m_invalidateAfterRowChanges = false;

    // The final signal is connected anew for each change, to be the last one to handle it
    const auto finishAfter = [this, sourceModel] (auto signal) {
        return [this, sourceModel, signal] (const QModelIndex&, int first) {
            m_rowsChanging = true;
            connect(sourceModel, signal, m_rowChangesContext, [this, first] {
                m_rowsChanging = false;
                if (std::exchange(m_invalidateAfterRowChanges, false) || dependsOnRowsFrom(first))
                    invalidate();
            }, Qt::SingleShotConnection);
        };
    };
    connect(sourceModel, &QAbstractItemModel::rowsAboutToBeInserted,
            m_rowChangesContext, finishAfter(&QAbstractItemModel::rowsInserted));
    connect(sourceModel, &QAbstractItemModel::rowsAboutToBeRemoved,
            m_rowChangesContext, finishAfter(&QAbstractItemModel::rowsRemoved));
}

// Whether the filter can give different results for the rows from firstRow on
bool IndexFilter::dependsOnRowsFrom(int firstRow) const
{
    const auto minimum = toBound(m_minimumIndex);
    const auto maximum = toBound(m_maximumIndex);
    return (minimum && (*minimum < 0 || firstRow < *minimum))
        || (maximum && (*maximum < 0 || firstRow <= *maximum));
}

}
