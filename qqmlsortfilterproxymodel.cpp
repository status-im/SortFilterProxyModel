#include "qqmlsortfilterproxymodel.h"
#include <QtQml>
#include <algorithm>
#include <utility>
#include "filters/filter.h"
#include "sorters/sorter.h"
#include "proxyroles/proxyrole.h"

namespace qqsfpm {

/*!
    \qmltype SortFilterProxyModel
    \inqmlmodule SortFilterProxyModel
    \ingroup SortFilterProxyModel
    \ingroup FilterContainer
    \ingroup SorterContainer
    \brief Filters and sorts data coming from a source \l {https://doc.qt.io/qt-6/qabstractitemmodel.html} {QAbstractItemModel}.

    The SortFilterProxyModel type provides support for filtering and sorting data coming from a source model.
    \sa FilterContainer, SorterContainer
*/
QQmlSortFilterProxyModel::QQmlSortFilterProxyModel(QObject *parent) :
    QSortFilterProxyModel(parent),
#ifdef SFPM_DELAYED
    m_delayed(true)
#else
    m_delayed(false)
#endif
{
    connect(this, &QAbstractProxyModel::sourceModelChanged, this, &QQmlSortFilterProxyModel::updateRoles);
    connect(this, &QAbstractItemModel::modelReset, this, &QQmlSortFilterProxyModel::updateRoles);
    connect(this, &QAbstractItemModel::rowsInserted, this, &QQmlSortFilterProxyModel::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &QQmlSortFilterProxyModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &QQmlSortFilterProxyModel::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &QQmlSortFilterProxyModel::countChanged);
    connect(this, &QAbstractItemModel::dataChanged, this, &QQmlSortFilterProxyModel::onDataChanged);
    // Every change that sorts all rows again emits one of these first
    connect(this, &QAbstractItemModel::layoutAboutToBeChanged, this, &QQmlSortFilterProxyModel::dropSortKeys);
    connect(this, &QAbstractItemModel::layoutChanged, this, &QQmlSortFilterProxyModel::dropSortKeys);
    connect(this, &QAbstractItemModel::modelReset, this, &QQmlSortFilterProxyModel::dropSortKeys);
    setDynamicSortFilter(true);
    // Without a sort column the sorters are not used
    QSortFilterProxyModel::sort(0);
}

/*!
    \qmlproperty QAbstractItemModel* SortFilterProxyModel::sourceModel

    The source model of this proxy model
*/

/*!
    \qmlproperty int SortFilterProxyModel::count

    The number of rows in the proxy model (not filtered out the source model)
*/
int QQmlSortFilterProxyModel::count() const
{
    return rowCount();
}

/*!
    \qmlproperty bool SortFilterProxyModel::delayed

    Delay the execution of filters, sorters and proxyRoles until the next event loop.
    This can be used as an optimization when multiple filters, sorters or proxyRoles are changed in a single event loop.
    They will be executed once in a single batch at the next event loop instead of being executed in multiple sequential batches.

    By default, the SortFilterProxyModel is not delayed, unless the \c SFPM_DELAYED environment variable is defined at compile time.
*/
bool QQmlSortFilterProxyModel::delayed() const
{
    return m_delayed;
}

void QQmlSortFilterProxyModel::setDelayed(bool delayed)
{
    if (m_delayed == delayed)
        return;

    m_delayed = delayed;
    Q_EMIT delayedChanged();
}

const QString& QQmlSortFilterProxyModel::filterRoleName() const
{
    return m_filterRoleName;
}

void QQmlSortFilterProxyModel::setFilterRoleName(const QString& filterRoleName)
{
    if (m_filterRoleName == filterRoleName)
        return;

    m_filterRoleName = filterRoleName;
    updateFilterRole();
    Q_EMIT filterRoleNameChanged();
}

QString QQmlSortFilterProxyModel::filterPattern() const
{
    return filterRegularExpression().pattern();
}

void QQmlSortFilterProxyModel::setFilterPattern(const QString& filterPattern)
{
    QRegularExpression regExp = filterRegularExpression();
    if (regExp.pattern() == filterPattern)
        return;

    regExp.setPattern(filterPattern);
    QSortFilterProxyModel::setFilterRegularExpression(regExp);
    Q_EMIT filterPatternChanged();
}

const QVariant& QQmlSortFilterProxyModel::filterValue() const
{
    return m_filterValue;
}

void QQmlSortFilterProxyModel::setFilterValue(const QVariant& filterValue)
{
    if (m_filterValue == filterValue)
        return;

    m_filterValue = filterValue;
    queueInvalidateFilter();
    Q_EMIT filterValueChanged();
}

/*!
    \qmlproperty string SortFilterProxyModel::sortRoleName

    The role name of the source model's data used for the sorting.

    \sa {https://doc.qt.io/qt-6/qsortfilterproxymodel.html#sortRole-prop} {sortRole}, roleForName
*/
const QString& QQmlSortFilterProxyModel::sortRoleName() const
{
    return m_sortRoleName;
}

void QQmlSortFilterProxyModel::setSortRoleName(const QString& sortRoleName)
{
    if (m_sortRoleName == sortRoleName)
        return;

    m_sortRoleName = sortRoleName;
    updateSortRole();
    Q_EMIT sortRoleNameChanged();
}

bool QQmlSortFilterProxyModel::ascendingSortOrder() const
{
    return m_ascendingSortOrder;
}

void QQmlSortFilterProxyModel::setAscendingSortOrder(bool ascendingSortOrder)
{
    if (m_ascendingSortOrder == ascendingSortOrder)
        return;

    m_ascendingSortOrder = ascendingSortOrder;
    Q_EMIT ascendingSortOrderChanged();
    queueResort();
}

/*!
    \qmlproperty list<Filter> SortFilterProxyModel::filters

    This property holds the list of filters for this proxy model. To be included in the model, a row of the source model has to be accepted by all the top level filters of this list.

    \sa Filter, FilterContainer
*/

/*!
    \qmlproperty list<Sorter> SortFilterProxyModel::sorters

    This property holds the list of sorters for this proxy model. The rows of the source model are sorted by the sorters of this list, in their order of insertion.

    \sa Sorter, SorterContainer
*/

/*!
    \qmlproperty list<ProxyRole> SortFilterProxyModel::proxyRoles

    This property holds the list of proxy roles for this proxy model. Each proxy role adds a new custom role to the model.

    \sa ProxyRole
*/

void QQmlSortFilterProxyModel::classBegin()
{
    m_completed = false;
}

void QQmlSortFilterProxyModel::componentComplete()
{
    m_completed = true;

    for (const auto& filter : std::as_const(m_filters))
        filter->proxyModelCompleted(*this);
    for (const auto& sorter : std::as_const(m_sorters))
        sorter->proxyModelCompleted(*this);
    for (const auto& proxyRole : std::as_const(m_proxyRoles))
        proxyRole->proxyModelCompleted(*this);

    // There were no rows until now, so the accepted ones are inserted in the right order
    invalidateFilter();
}

QVariant QQmlSortFilterProxyModel::sourceData(const QModelIndex& sourceIndex, const QString& roleName) const
{
    // Without a name it is role 0, usually Qt::DisplayRole
    return sourceData(sourceIndex, roleName.isEmpty() ? 0 : roleToRead(roleName));
}

QVariant QQmlSortFilterProxyModel::sourceData(const QModelIndex &sourceIndex, int role) const
{
    if (!sourceModel() || role == -1)
        return {};

    QPair<ProxyRole*, QString> proxyRolePair = m_proxyRoleMap[role];
    if (ProxyRole* proxyRole = proxyRolePair.first)
        return proxyRole->roleData(sourceIndex, *this, proxyRolePair.second);

    return sourceModel()->data(sourceIndex, role);
}

int QQmlSortFilterProxyModel::roleToRead(const QString& roleName) const
{
    const int role = roleForName(roleName);

    // While a ListModel gets its first row, its roles are not known yet and the signals are blocked
    if (role == -1 && !roleName.isEmpty() && !signalsBlocked() && !m_unknownRoleNames.contains(roleName)) {
        m_unknownRoleNames.insert(roleName);
        qmlWarning(this) << "Unknown role name \"" << roleName << "\"";
    }
    return role;
}

std::shared_ptr<void>& QQmlSortFilterProxyModel::sortKeys(const Sorter* sorter) const
{
    for (auto& keys : m_sortKeys) {
        if (keys.first == sorter)
            return keys.second;
    }
    queueDropSortKeys();
    return m_sortKeys.emplace_back(sorter, nullptr).second;
}

// The base class does not tell when it has finished sorting
void QQmlSortFilterProxyModel::queueDropSortKeys() const
{
    if (std::exchange(m_dropSortKeysQueued, true))
        return;
    QMetaObject::invokeMethod(const_cast<QQmlSortFilterProxyModel*>(this), [this] {
        m_dropSortKeysQueued = false;
        dropSortKeys();
    }, Qt::QueuedConnection);
}

void QQmlSortFilterProxyModel::dropSortKeys() const
{
    if (!m_sortKeys.empty())
        m_sortKeys = {};
}

int QQmlSortFilterProxyModel::rowCount(const QModelIndex& parent) const
{
    // The first call sorts the rows, free the memory without waiting for the event loop
    const int rows = QSortFilterProxyModel::rowCount(parent);
    dropSortKeys();
    return rows;
}

QVariant QQmlSortFilterProxyModel::data(const QModelIndex &index, int role) const
{
    return sourceData(mapToSource(index), role);
}

QHash<int, QByteArray> QQmlSortFilterProxyModel::roleNames() const
{
    return m_roleNames.isEmpty() && sourceModel() ? sourceModel()->roleNames() : m_roleNames;
}

/*!
    \qmlmethod int SortFilterProxyModel::roleForName(string roleName)

    Returns the role number for the given \a roleName.
    If no role is found for this \a roleName, \c -1 is returned.
*/

int QQmlSortFilterProxyModel::roleForName(const QString& roleName) const
{
    return m_roleIds.value(roleName, -1);
}

/*!
    \qmlmethod object SortFilterProxyModel::get(int row)

    Return the item at \a row in the proxy model as a map of all its roles. This allows the item data to be read (not modified) from JavaScript.
*/
QVariantMap QQmlSortFilterProxyModel::get(int row) const
{
    QVariantMap map;
    QModelIndex modelIndex = index(row, 0);
    QHash<int, QByteArray> roles = roleNames();
    for (auto it = roles.cbegin(); it != roles.cend(); ++it)
        map.insert(it.value(), data(modelIndex, it.key()));
    return map;
}

/*!
    \qmlmethod variant SortFilterProxyModel::get(int row, string roleName)

    Return the data for the given \a roleName of the item at \a row in the proxy model. This allows the role data to be read (not modified) from JavaScript.
    This equivalent to calling \c {data(index(row, 0), roleForName(roleName))}.
*/
QVariant QQmlSortFilterProxyModel::get(int row, const QString& roleName) const
{
    return data(index(row, 0), roleForName(roleName));
}

/*!
    \qmlmethod index SortFilterProxyModel::mapToSource(index proxyIndex)

    Returns the source model index corresponding to the given \a proxyIndex from the SortFilterProxyModel.
*/
QModelIndex QQmlSortFilterProxyModel::mapToSource(const QModelIndex& proxyIndex) const
{
    return QSortFilterProxyModel::mapToSource(proxyIndex);
}

/*!
    \qmlmethod int SortFilterProxyModel::mapToSource(int proxyRow)

    Returns the source model row corresponding to the given \a proxyRow from the SortFilterProxyModel.
    Returns -1 if there is no corresponding row.
*/
int QQmlSortFilterProxyModel::mapToSource(int proxyRow) const
{
    QModelIndex proxyIndex = index(proxyRow, 0);
    QModelIndex sourceIndex = mapToSource(proxyIndex);
    return sourceIndex.isValid() ? sourceIndex.row() : -1;
}

/*!
    \qmlmethod QModelIndex SortFilterProxyModel::mapFromSource(QModelIndex sourceIndex)

    Returns the model index in the SortFilterProxyModel given the \a sourceIndex from the source model.
*/
QModelIndex QQmlSortFilterProxyModel::mapFromSource(const QModelIndex& sourceIndex) const
{
    return QSortFilterProxyModel::mapFromSource(sourceIndex);
}

/*!
    \qmlmethod int SortFilterProxyModel::mapFromSource(int sourceRow)

    Returns the row in the SortFilterProxyModel given the \a sourceRow from the source model.
    Returns -1 if there is no corresponding row.
*/
int QQmlSortFilterProxyModel::mapFromSource(int sourceRow) const
{
    QModelIndex proxyIndex;
    if (QAbstractItemModel* source = sourceModel()) {
        QModelIndex sourceIndex = source->index(sourceRow, 0);
        proxyIndex = mapFromSource(sourceIndex);
    }
    return proxyIndex.isValid() ? proxyIndex.row() : -1;
}

bool QQmlSortFilterProxyModel::filterAcceptsRow(int source_row, const QModelIndex& source_parent) const
{
    // An incomplete proxy has not had its filters set up yet, so it cannot decide. Passing
    // every source row through in the meantime makes the proxy transparent for the whole of
    // QML component construction: anything built in that window (a Repeater, say, which has
    // no delegate reuse) materialises a delegate per source row and discards it once
    // componentComplete() invalidates the filter. Exposing nothing instead is the safe half
    // of that choice — componentComplete() calls invalidateFilter(), so the accepted rows are
    // inserted through the normal path.
    if (!m_completed)
        return false;

    // All rows are filtered before they are sorted for the first time or added. What was read for an
    // earlier sort can be outdated then: another source, changed proxy roles.
    dropSortKeys();

    QModelIndex sourceIndex = sourceModel()->index(source_row, 0, source_parent);
    bool valueAccepted = !m_filterValue.isValid() || ( m_filterValue == sourceModel()->data(sourceIndex, filterRole()) );
    bool baseAcceptsRow = valueAccepted && QSortFilterProxyModel::filterAcceptsRow(source_row, source_parent);
    baseAcceptsRow = baseAcceptsRow && std::all_of(m_filters.begin(), m_filters.end(),
        [=] (Filter* filter) {
            return filter->filterAcceptsRow(sourceIndex, *this);
        }
    );
    return baseAcceptsRow;
}

bool QQmlSortFilterProxyModel::lessThan(const QModelIndex& source_left, const QModelIndex& source_right) const
{
    if (m_completed) {
        if (!m_sortRoleName.isEmpty()) {
            if (QSortFilterProxyModel::lessThan(source_left, source_right))
                return m_ascendingSortOrder;
            if (QSortFilterProxyModel::lessThan(source_right, source_left))
                return !m_ascendingSortOrder;
        }
        for (const auto& sorter : sortersByPriority()) {
            if (sorter->enabled()) {
                int comparison = sorter->compareRows(source_left, source_right, *this);
                if (comparison != 0)
                    return comparison < 0;
            }
        }
    }
    return source_left.row() < source_right.row();
}

void QQmlSortFilterProxyModel::resetInternalData()
{
    QSortFilterProxyModel::resetInternalData();
    updateRoleNames();
}

void QQmlSortFilterProxyModel::setSourceModel(QAbstractItemModel *sourceModel)
{
    if (this->sourceModel() == sourceModel)
        return;

    disconnect(m_sourceDestroyedConnection);

    // Connected before the base class connects, which sorts in its slots. After the other changes
    // the proxy emits its own signals before it sorts.
    delete m_sortKeysSignalsContext;
    m_sortKeysSignalsContext = nullptr;
    if (sourceModel) {
        using QAIM = QAbstractItemModel;

        auto* ctx = m_sortKeysSignalsContext = new QObject(this);
        const auto drop = [this] { dropSortKeys(); };
        connect(sourceModel, &QAIM::dataChanged, ctx, drop);
        connect(sourceModel, &QAIM::rowsInserted, ctx, drop);
        connect(sourceModel, &QAIM::rowsRemoved, ctx, drop);
    }

    QSortFilterProxyModel::setSourceModel(sourceModel);

    // The base class drops a destroyed source without resetting the model. Its connection was
    // made first, so sourceModel() is already null when the roles are updated.
    if (sourceModel)
        m_sourceDestroyedConnection = connect(sourceModel, &QObject::destroyed,
                                              this, &QQmlSortFilterProxyModel::updateRoleNames);

    // QML built-in type ListModel behaves in a specific way regarding roles
    // initialization (QTBUG-57971). Empty model has no roles, they become
    // available after first insertion. However modelAboutToBeReset/modelReset
    // is not emited. It means that roles may change not only in between model
    // resets but also on the first insertion.
    //
    // The provided workaround causes that initial insert initializing roles in
    // ListModel is converted into a model reset emited from SFPM. Thanks to
    // that the roles are not only correctly initialized but also the issue is
    // no longer propagated to other proxies using SFPM as it's source (because
    // SFPM will emit model reset instead of insertions signals in that special
    // case).
    auto disconnect = [this] {
        delete m_qtbug_57971_signalsContext;
        m_qtbug_57971_signalsContext = nullptr;
    };

    disconnect();

    if (sourceModel && sourceModel->roleNames().isEmpty()
        && sourceModel->rowCount() == 0) {

        auto& ctx = m_qtbug_57971_signalsContext;
        ctx = new QObject(this);

        using QAIM = QAbstractItemModel;

        connect(sourceModel, &QAIM::rowsAboutToBeInserted, ctx, [this] () {
            this->beginResetModel();
            this->blockSignals(true);
        });

        connect(sourceModel, &QAIM::rowsInserted, ctx, [this, disconnect] () {
            this->blockSignals(false);
            this->initRoles();
            this->endResetModel();

            disconnect();
        });

        connect(sourceModel, &QAIM::modelReset, ctx, [this, disconnect] () {
            if (!this->sourceModel()->roleNames().isEmpty()
                || this->sourceModel()->rowCount() != 0)
                disconnect();
        });
    }
}

// Runs the slot now, or once in the next event loop iteration if the proxy is delayed
void QQmlSortFilterProxyModel::runOrQueue(bool& queued, void (QQmlSortFilterProxyModel::*slot)())
{
    if (!m_completed)
        return;

    if (!m_delayed)
        (this->*slot)();
    else if (!std::exchange(queued, true))
        QMetaObject::invokeMethod(this, slot, Qt::QueuedConnection);
}

void QQmlSortFilterProxyModel::queueInvalidateFilter()
{
    runOrQueue(m_invalidateFilterQueued, &QQmlSortFilterProxyModel::invalidateFilter);
}

void QQmlSortFilterProxyModel::invalidateFilter()
{
    m_invalidateFilterQueued = false;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    // beginFilterChange() is skipped on purpose: it has to be called before the filter parameters
    // change, and it would build the mapping (filter all rows) of a proxy that nobody reads yet.
    endFilterChange();
#else
    QSortFilterProxyModel::invalidateFilter();
#endif
}

void QQmlSortFilterProxyModel::queueResort()
{
    runOrQueue(m_resortQueued, &QQmlSortFilterProxyModel::resort);
}

// Sorts the accepted rows in place. QSortFilterProxyModel::invalidate() would also filter all rows
// again and hide added and removed rows in a layoutChanged without a hint, after which views
// create all their delegates again.
void QQmlSortFilterProxyModel::resort()
{
    m_resortQueued = false;
    // Each of these sorts only in one of the modes, even if nothing changes for the base class
    if (dynamicSortFilter()) {
        // The setter removes a binding of the property
        auto binding = bindableDynamicSortFilter().takeBinding();
        setDynamicSortFilter(true);
        if (!binding.isNull())
            bindableDynamicSortFilter().setBinding(binding);
    } else {
        sort(sortColumn(), sortOrder());
    }
}

const QList<Sorter*>& QQmlSortFilterProxyModel::sortersByPriority() const
{
    if (m_sortersByPriority.isEmpty() && !m_sorters.isEmpty()) {
        m_sortersByPriority = m_sorters;
        std::stable_sort(m_sortersByPriority.begin(), m_sortersByPriority.end(),
                         [] (const Sorter* a, const Sorter* b) {
                             return a->priority() > b->priority();
                         });
    }
    return m_sortersByPriority;
}

void QQmlSortFilterProxyModel::resetSortersByPriority()
{
    m_sortersByPriority.clear();
    dropSortKeys(); // a new sorter can get the address of a removed one
}

void QQmlSortFilterProxyModel::updateRoleNames()
{
    m_roleNames.clear();
    m_roleIds.clear();
    m_proxyRoleMap.clear();
    m_proxyRoleNumbers.clear();
    if (!sourceModel())
        return;

    m_roleNames = sourceModel()->roleNames();

    auto roles = m_roleNames.keys();
    auto maxIt = std::max_element(roles.cbegin(), roles.cend());
    int maxRole = maxIt != roles.cend() ? *maxIt : -1;
    for (auto proxyRole : std::as_const(m_proxyRoles)) {
        const auto proxyRoleNames = proxyRole->names();
        for (const auto &roleName : proxyRoleNames) {
            ++maxRole;
            m_roleNames[maxRole] = roleName.toUtf8();
            m_proxyRoleMap[maxRole] = {proxyRole, roleName};
            m_proxyRoleNumbers.append(maxRole);
        }
    }

    // For a name used by several roles keep the first one, like QHash::key()
    for (auto it = m_roleNames.cbegin(); it != m_roleNames.cend(); ++it) {
        const QString roleName = QString::fromUtf8(it.value());
        if (!m_roleIds.contains(roleName))
            m_roleIds.insert(roleName, it.key());
    }
}

void QQmlSortFilterProxyModel::updateFilterRole()
{
    QList<int> filterRoles = roleNames().keys(m_filterRoleName.toUtf8());
    if (!filterRoles.empty())
    {
        setFilterRole(filterRoles.first());
    }
}

void QQmlSortFilterProxyModel::updateSortRole()
{
    QList<int> sortRoles = roleNames().keys(m_sortRoleName.toUtf8());
    if (!sortRoles.empty())
    {
        setSortRole(sortRoles.first());
        queueResort();
    }
}

void QQmlSortFilterProxyModel::updateRoles()
{
    updateFilterRole();
    updateSortRole();
}

void QQmlSortFilterProxyModel::initRoles()
{
    resetInternalData();
    updateRoles();
}

void QQmlSortFilterProxyModel::onDataChanged(const QModelIndex& topLeft, const QModelIndex& bottomRight, const QVector<int>& roles)
{
    Q_UNUSED(roles);
    if (!roles.isEmpty() && !m_proxyRoleNumbers.empty() && roles != m_proxyRoleNumbers)
        Q_EMIT dataChanged(topLeft, bottomRight, m_proxyRoleNumbers);
}

void QQmlSortFilterProxyModel::queueInvalidateProxyRoles()
{
    // Filters and sorters can use proxy roles
    queueInvalidateFilter();
    if (!m_sorters.isEmpty() || !m_sortRoleName.isEmpty())
        queueResort();
    runOrQueue(m_invalidateProxyRolesQueued, &QQmlSortFilterProxyModel::invalidateProxyRoles);
}

void QQmlSortFilterProxyModel::invalidateProxyRoles()
{
    m_invalidateProxyRolesQueued = false;
    if (rowCount() > 0)
        Q_EMIT dataChanged(index(0,0), index(rowCount() - 1, columnCount() - 1), m_proxyRoleNumbers);
}

void QQmlSortFilterProxyModel::onFilterAppended(Filter* filter)
{
    if (m_completed)
        filter->proxyModelCompleted(*this);
    m_filterConnections.add(filter, connect(filter, &Filter::invalidated, this, &QQmlSortFilterProxyModel::queueInvalidateFilter));
    queueInvalidateFilter();
}

void QQmlSortFilterProxyModel::onFilterRemoved(Filter* filter)
{
    Q_UNUSED(filter)
    queueInvalidateFilter();
}

void QQmlSortFilterProxyModel::onFiltersCleared()
{
    queueInvalidateFilter();
}

void QQmlSortFilterProxyModel::onSorterAppended(Sorter* sorter)
{
    if (m_completed)
        sorter->proxyModelCompleted(*this);
    m_sorterConnections.add(sorter, connect(sorter, &Sorter::priorityChanged, this, &QQmlSortFilterProxyModel::resetSortersByPriority));
    m_sorterConnections.add(sorter, connect(sorter, &Sorter::invalidated, this, &QQmlSortFilterProxyModel::queueResort));
    resetSortersByPriority();
    queueResort();
}

void QQmlSortFilterProxyModel::onSorterRemoved(Sorter* sorter)
{
    Q_UNUSED(sorter)
    resetSortersByPriority();
    queueResort();
}

void QQmlSortFilterProxyModel::onSortersCleared()
{
    resetSortersByPriority();
    queueResort();
}

void QQmlSortFilterProxyModel::onProxyRoleAppended(ProxyRole *proxyRole)
{
    beginResetModel();
    m_proxyRoleConnections.add(proxyRole, connect(proxyRole, &ProxyRole::invalidated, this, &QQmlSortFilterProxyModel::queueInvalidateProxyRoles));
    m_proxyRoleConnections.add(proxyRole, connect(proxyRole, &ProxyRole::namesAboutToBeChanged, this, &QQmlSortFilterProxyModel::beginResetModel));
    m_proxyRoleConnections.add(proxyRole, connect(proxyRole, &ProxyRole::namesChanged, this, &QQmlSortFilterProxyModel::endResetModel));
    endResetModel();
    if (m_completed)
        proxyRole->proxyModelCompleted(*this);
}

void QQmlSortFilterProxyModel::onProxyRoleRemoved(ProxyRole *proxyRole)
{
    Q_UNUSED(proxyRole)
    beginResetModel();
    endResetModel();
}

void QQmlSortFilterProxyModel::onProxyRolesCleared()
{
    beginResetModel();
    endResetModel();
}

void registerQQmlSortFilterProxyModelTypes() {
    qmlRegisterType<QQmlSortFilterProxyModel>("SortFilterProxyModel", 0, 2, "SortFilterProxyModel");
}

Q_COREAPP_STARTUP_FUNCTION(registerQQmlSortFilterProxyModelTypes)

}
