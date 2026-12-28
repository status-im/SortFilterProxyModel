import QtQuick
import QtTest
import SortFilterProxyModel

Item {
    id: root

    width: 100
    height: 200

    property bool ascending: true
    property string separator: ""
    property int created: 0

    ListModel {
        id: listModel
        ListElement { value: 2; group: 0 }
        ListElement { value: 1; group: 1 }
        ListElement { value: 4; group: 0 }
        ListElement { value: 3; group: 0 }
    }

    SortFilterProxyModel {
        id: proxy
        sourceModel: listModel
        proxyRoles: JoinRole { name: "joined"; roleNames: ["group"]; separator: root.separator }
        filters: ValueFilter { roleName: "joined"; value: "0" }
        sorters: RoleSorter { roleName: "value"; ascendingOrder: root.ascending }
    }

    ListView {
        id: view
        anchors.fill: parent
        model: proxy
        delegate: Item {
            required property int value
            width: 100
            height: 10
            Component.onCompleted: ++root.created
        }
    }

    TestCase {
        name: "Delegates"
        when: windowShown

        function shownValues() {
            view.forceLayout()
            const values = []
            for (let i = 0; i < view.count; ++i)
                values.push(view.itemAtIndex(i).value)
            return values
        }

        function init() {
            root.ascending = true
            compare(shownValues(), [2, 3, 4])
            root.created = 0
        }

        function test_sorterChange() {
            root.ascending = false
            compare(shownValues(), [4, 3, 2])
            compare(root.created, 0)
        }

        function test_proxyRoleChange() {
            root.separator = root.separator === "-" ? "" : "-"
            compare(shownValues(), [2, 3, 4])
            compare(root.created, 0)
        }
    }
}
