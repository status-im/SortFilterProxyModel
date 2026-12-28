#ifndef SORTKEYS_H
#define SORTKEYS_H

#include "qqmlsortfilterproxymodel.h"

#include <QHash>
#include <QModelIndex>

#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace qqsfpm {

// The values that a sorter compares, by source row, for the rows with the same parent. Each is read
// once during a sort. Values are only added.
template <typename Key>
class SortKeys
{
public:
    SortKeys(const QModelIndex& parent, int rowCount) : m_parent(parent), m_rowCount(rowCount) {}

    const QModelIndex& parent() const { return m_parent; }

    // Null when the key is not known. Valid until a key is added.
    const Key* find(int row) const
    {
        if (std::size_t(row) < m_all.size()) {
            const auto& key = m_all[std::size_t(row)];
            return key ? &*key : nullptr;
        }
        const auto it = m_some.constFind(row);
        return it == m_some.cend() ? nullptr : &*it;
    }

    void insert(int row, Key key)
    {
        constexpr int fewRows = 256;
        constexpr int rowsPerKey = 8;

        if (m_all.empty()) {
            if (m_rowCount > fewRows && m_some.size() < m_rowCount / rowsPerKey) {
                m_some.insert(row, std::move(key));
                return;
            }
            m_all.resize(std::size_t(m_rowCount));
            for (auto it = m_some.begin(); it != m_some.end(); ++it)
                m_all[std::size_t(it.key())] = std::move(it.value());
            m_some = {};
        }
        m_all[std::size_t(row)] = std::move(key);
    }

private:
    const QModelIndex m_parent;
    const int m_rowCount;
    // Inserting one row compares only a few others. It should not take memory for all rows, so
    // the keys are in the hash until there are many of them.
    QHash<int, Key> m_some;
    std::vector<std::optional<Key>> m_all;
};

// Compares two rows by their keys. Calls readKey(sourceIndex) for a key that is not known yet.
template <typename Key, typename ReadKey, typename CompareKeys>
int compareByKey(const Sorter* sorter, const QModelIndex& sourceLeft, const QModelIndex& sourceRight,
                 const QQmlSortFilterProxyModel& proxyModel, ReadKey readKey, CompareKeys compareKeys)
{
    const QModelIndex parent = sourceLeft.parent();
    std::shared_ptr<SortKeys<Key>> keys;
    const std::shared_ptr<void>& kept = proxyModel.sortKeys(sorter);
    if (const auto* known = static_cast<const SortKeys<Key>*>(kept.get()); known && known->parent() == parent) {
        const Key* left = known->find(sourceLeft.row());
        const Key* right = known->find(sourceRight.row());
        if (left && right)
            return compareKeys(*left, *right);
        keys = std::static_pointer_cast<SortKeys<Key>>(kept);
    } else {
        keys = std::make_shared<SortKeys<Key>>(parent, sourceLeft.model()->rowCount(parent));
        proxyModel.sortKeys(sorter) = keys;
    }

    // Reading can run any code, also code that makes the proxy drop the keys or add others
    for (const QModelIndex* sourceIndex : {&sourceLeft, &sourceRight}) {
        if (!keys->find(sourceIndex->row()))
            keys->insert(sourceIndex->row(), readKey(*sourceIndex));
    }
    return compareKeys(*keys->find(sourceLeft.row()), *keys->find(sourceRight.row()));
}

}

#endif // SORTKEYS_H
