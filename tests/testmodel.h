#ifndef TESTMODEL_H
#define TESTMODEL_H

#include <QAbstractListModel>
#include <QVariant>

// List model for tests: a row is a list of values, one per role.
// Unlike ListModel it can move rows, reset itself and emit dataChanged without roles.
class TestModel : public QAbstractListModel
{
    Q_OBJECT

public:
    using Row = QVariantList;

    explicit TestModel(const QStringList& roles, QObject* parent = nullptr)
        : QAbstractListModel(parent), m_roles(roles)
    {
    }

    int rowCount(const QModelIndex& parent = {}) const override
    {
        return parent.isValid() ? 0 : int(m_rows.size());
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!checkIndex(index, CheckIndexOption::IndexIsValid))
            return {};
        return m_rows.at(index.row()).value(role - Qt::UserRole);
    }

    QHash<int, QByteArray> roleNames() const override
    {
        QHash<int, QByteArray> names;
        for (int i = 0; i < m_roles.size(); ++i)
            names.insert(Qt::UserRole + i, m_roles.at(i).toUtf8());
        return names;
    }

    const QList<Row>& rows() const { return m_rows; }

    void append(const Row& row) { insert(rowCount(), row); }

    void insert(int at, const Row& row)
    {
        beginInsertRows({}, at, at);
        m_rows.insert(at, row);
        endInsertRows();
    }

    void remove(int at)
    {
        beginRemoveRows({}, at, at);
        m_rows.removeAt(at);
        endRemoveRows();
    }

    // Moves the row before the row "to", like QAbstractItemModel::beginMoveRows.
    // Does nothing when that would leave the row in place.
    void move(int from, int to)
    {
        if (!beginMoveRows({}, from, from, {}, to))
            return;
        m_rows.move(from, to > from ? to - 1 : to);
        endMoveRows();
    }

    void set(int at, const QString& roleName, const QVariant& value, bool reportRole = true)
    {
        const int column = int(m_roles.indexOf(roleName));
        m_rows[at][column] = value;
        const QModelIndex changed = index(at);
        Q_EMIT dataChanged(changed, changed, reportRole ? QList<int>{Qt::UserRole + column} : QList<int>{});
    }

    void reset(const QList<Row>& rows) { reset(m_roles, rows); }

    void reset(const QStringList& roles, const QList<Row>& rows)
    {
        beginResetModel();
        m_roles = roles;
        m_rows = rows;
        endResetModel();
    }

private:
    QStringList m_roles;
    QList<Row> m_rows;
};

#endif // TESTMODEL_H
