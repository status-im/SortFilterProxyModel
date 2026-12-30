import QtQuick
import QtTest
import SortFilterProxyModel

Item {
    id: root

    property bool active: false
    property int minimum: 0
    property bool descending: false
    property int offset: 0
    property QtObject controller: null
    property int evaluations: 0

    ListModel {
        id: listModel
        ListElement { value: 3 }
        ListElement { value: 1 }
        ListElement { value: 2 }
    }

    SortFilterProxyModel {
        id: filterModel
        sourceModel: listModel
        filters: ExpressionFilter {
            expression: root.active ? model.value >= root.minimum : true
        }
    }

    SortFilterProxyModel {
        id: sorterModel
        sourceModel: listModel
        sorters: ExpressionSorter {
            expression: {
                if (!root.active)
                    return false
                return root.descending ? modelLeft.value > modelRight.value
                                       : modelLeft.value < modelRight.value
            }
        }
    }

    SortFilterProxyModel {
        id: keySorterModel
        sourceModel: listModel
        sorters: KeySorter {
            key: root.active ? (root.descending ? -model.value : model.value) : 0
        }
    }

    SortFilterProxyModel {
        id: roleModel
        sourceModel: listModel
        proxyRoles: ExpressionRole {
            name: "result"
            expression: root.active ? model.value + root.offset : 0
        }
    }

    SortFilterProxyModel {
        id: controllerModel
        sourceModel: listModel
        filters: ExpressionFilter {
            expression: model.value >= (root.controller?.limit ?? 0)
        }
    }

    Component {
        id: controllerComponent
        QtObject { property int limit: 2 }
    }

    SortFilterProxyModel {
        id: countingModel
        sourceModel: listModel
        proxyRoles: ExpressionRole {
            name: "result"
            expression: {
                root.evaluations++
                return model.value + root.offset
            }
        }
    }

    SignalSpy {
        id: roleSpy
        target: roleModel
        signalName: "dataChanged"
    }

    TestCase {
        name: "ExpressionDependencies"

        function values(model, role) {
            const result = []
            for (let i = 0; i < model.count; ++i)
                result.push(model.get(i, role))
            return result
        }

        function init() {
            root.active = false
            root.minimum = 0
            root.descending = false
            root.offset = 0
        }

        function test_filterAfterCondition() {
            root.active = true
            compare(values(filterModel, "value"), [3, 1, 2])
            root.minimum = 2
            compare(values(filterModel, "value"), [3, 2])
            root.minimum = 3
            compare(values(filterModel, "value"), [3])
        }

        function test_sorterAfterCondition() {
            root.active = true
            compare(values(sorterModel, "value"), [1, 2, 3])
            root.descending = true
            compare(values(sorterModel, "value"), [3, 2, 1])
        }

        function test_keySorterAfterCondition() {
            root.active = true
            compare(values(keySorterModel, "value"), [1, 2, 3])
            root.descending = true
            compare(values(keySorterModel, "value"), [3, 2, 1])
        }

        function test_roleAfterCondition() {
            root.active = true
            compare(values(roleModel, "result"), [3, 1, 2])
            roleSpy.clear()
            root.offset = 10
            compare(roleSpy.count, 1)
            compare(values(roleModel, "result"), [13, 11, 12])
        }

        function test_objectSetLater() {
            root.controller = controllerComponent.createObject(root)
            compare(values(controllerModel, "value"), [3, 2])
            root.controller.limit = 3
            compare(values(controllerModel, "value"), [3])
        }

        // An expression that changes a property it uses must not track it endlessly
        function test_expressionChangesItsDependency() {
            root.evaluations = 0
            root.offset = 10
            compare(values(countingModel, "result"), [13, 11, 12])
            verify(root.evaluations < 100)
        }
    }
}
