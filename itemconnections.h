#ifndef ITEMCONNECTIONS_H
#define ITEMCONNECTIONS_H

#include <QHash>
#include <QList>
#include <QObject>

#include <utility>

namespace qqsfpm {

// Signal connections of the items (filters, sorters, proxy roles) of a container, to disconnect the
// items that leave it. Keeps connection handles, because an item may be already destroyed by then.
class ItemConnections
{
public:
    void add(const void* item, const QMetaObject::Connection& connection)
    {
        m_connections[item].append(connection);
    }

    void disconnectItem(const void* item)
    {
        const auto connections = m_connections.take(item);
        for (const auto& connection : connections)
            QObject::disconnect(connection);
    }

    void disconnectAll()
    {
        for (const auto& connections : std::as_const(m_connections)) {
            for (const auto& connection : connections)
                QObject::disconnect(connection);
        }
        m_connections.clear();
    }

private:
    QHash<const void*, QList<QMetaObject::Connection>> m_connections;
};

}

#endif // ITEMCONNECTIONS_H
