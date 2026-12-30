import QtQuick
import QtQml.Models
import QtTest
import SortFilterProxyModel

Item {
    ListModel {
        id: listModel
        ListElement { name: "bob"; nickname: ""; age: 30 }
        ListElement { name: "Zoe"; nickname: "alice"; age: 20 }
        ListElement { name: "Carl"; nickname: ""; age: 30 }
        ListElement { name: "dave"; nickname: "Yan"; age: 25 }
    }

    SortFilterProxyModel {
        id: proxyModel
        property bool byAge: false
        sourceModel: listModel
    }

    property list<KeySorter> sorters: [
        KeySorter {
            property string tag: "number"
            property var expectedValues: ["Zoe", "dave", "bob", "Carl"]
            key: model.age
        },
        KeySorter {
            property string tag: "descending"
            property var expectedValues: ["bob", "Carl", "dave", "Zoe"]
            key: age
            sortOrder: Qt.DescendingOrder
        },
        KeySorter {
            property string tag: "string"
            property var expectedValues: ["Zoe", "bob", "Carl", "dave"]
            key: (model.nickname || model.name).toLowerCase()
        },
        KeySorter {
            property string tag: "index"
            property var expectedValues: ["dave", "Carl", "Zoe", "bob"]
            key: -index
        }
    ]

    KeySorter {
        id: dependentSorter
        key: proxyModel.byAge ? model.age : model.name
    }

    TestCase {
        name: "KeySorterTests"

        function names() {
            const result = []
            for (let i = 0; i < proxyModel.count; ++i)
                result.push(proxyModel.get(i, "name"))
            return result
        }

        function test_order_data() {
            return sorters
        }

        function test_order(sorter) {
            proxyModel.sorters = sorter
            compare(names(), sorter.expectedValues)
        }

        function test_propertyChange() {
            proxyModel.sorters = dependentSorter
            compare(names(), ["Carl", "Zoe", "bob", "dave"])
            proxyModel.byAge = true
            compare(names(), ["Zoe", "dave", "bob", "Carl"])
            proxyModel.byAge = false
            compare(names(), ["Carl", "Zoe", "bob", "dave"])
        }
    }
}
