import QtQml.Models
import QtQuick
import QtTest
import SortFilterProxyModel

Item {
    id: root

    ListModel {
        id: listModel
        ListElement { value: 3; name: "c" }
        ListElement { value: 1; name: "a" }
        ListElement { value: 2; name: "b" }
    }

    Component {
        id: emptyModelComponent
        ListModel {}
    }

    Component {
        id: proxyComponent
        SortFilterProxyModel {}
    }

    Component { id: valueFilter; ValueFilter { value: 3 } }
    Component { id: regExpFilter; RegExpFilter { pattern: "a" } }
    Component { id: rangeFilter; RangeFilter { minimumValue: 2; minimumInclusive: false } }
    Component { id: roleSorter; RoleSorter {} }
    Component { id: stringSorter; StringSorter {} }
    Component { id: joinRole; JoinRole { name: "joined" } }

    Component {
        id: differenceComponent
        SortFilterProxyModel {
            sourceModel: listModel
            sorters: ExpressionSorter { expression: modelLeft.value - modelRight.value }
        }
    }

    Component {
        id: truthyComponent
        SortFilterProxyModel {
            sourceModel: listModel
            // A number where any value but 0 means true
            sorters: ExpressionSorter { expression: modelRight.value === 3 && modelLeft.value }
        }
    }

    Component {
        id: noProxyRolesComponent
        SortFilterProxyModel {
            filters: ValueFilter { roleName: "value"; value: 1 }
            sorters: RoleSorter { roleName: "value" }
        }
    }

    Component {
        id: proxyRoleComponent
        SortFilterProxyModel {
            proxyRoles: JoinRole { name: "joined"; roleNames: ["name"] }
            filters: ValueFilter { roleName: "value"; value: 1 }
            sorters: RoleSorter { roleName: "value" }
        }
    }

    TestCase {
        name: "WarningsTest"

        function values(proxy, role) {
            const result = []
            for (let i = 0; i < proxy.count; ++i)
                result.push(proxy.get(i, role))
            return result
        }

        function test_unknownRole_data() {
            return [
                { tag: "ValueFilter", list: "filters", component: valueFilter, expected: [] },
                { tag: "RegExpFilter", list: "filters", component: regExpFilter, expected: [] },
                { tag: "RangeFilter", list: "filters", component: rangeFilter, expected: [] },
                { tag: "RoleSorter", list: "sorters", component: roleSorter, expected: [3, 1, 2] },
                { tag: "StringSorter", list: "sorters", component: stringSorter, expected: [3, 1, 2] }
            ]
        }

        // One warning, for any number of rows and changes
        function test_unknownRole(data) {
            ignoreWarning(/tst_warnings.qml.*Unknown role name "vlaue"/)
            failOnWarning(/.?/)
            const item = createTemporaryObject(data.component, root, { roleName: "vlaue" })
            const proxy = createTemporaryObject(proxyComponent, root, { sourceModel: listModel })
            proxy[data.list] = [item]
            compare(values(proxy, "value"), data.expected)
            listModel.setProperty(0, "value", 4)
            listModel.setProperty(0, "value", 3)
            compare(values(proxy, "value"), data.expected)
        }

        function test_unknownRoleOfProxyRole() {
            ignoreWarning(/Unknown role name "vlaue"/)
            failOnWarning(/.?/)
            const role = createTemporaryObject(joinRole, root, { roleNames: ["name", "vlaue"], separator: "-" })
            const proxy = createTemporaryObject(proxyComponent, root, { sourceModel: listModel })
            proxy.proxyRoles = [role]
            compare(values(proxy, "joined"), ["c-", "a-", "b-"])
        }

        function test_noRoleName() {
            failOnWarning(/.?/)
            const source = createTemporaryObject(emptyModelComponent, root)
            source.append([{ text: "b" }, { text: "a" }])
            const filter = createTemporaryObject(regExpFilter, root)
            const proxy = createTemporaryObject(proxyComponent, root, { sourceModel: source })
            proxy.filters = [filter]
            proxy.sorters = [createTemporaryObject(roleSorter, root)]
            compare(values(proxy, "text"), ["a"]) // the filter uses the first role
        }

        function test_rolesAddedWithFirstRow_data() {
            return [
                { tag: "no proxy roles", component: noProxyRolesComponent, role: "name" },
                { tag: "proxy role", component: proxyRoleComponent, role: "joined" }
            ]
        }

        // An empty ListModel has no roles
        function test_rolesAddedWithFirstRow(data) {
            failOnWarning(/.?/)
            const source = createTemporaryObject(emptyModelComponent, root)
            const proxy = createTemporaryObject(data.component, root, { sourceModel: source })
            compare(proxy.count, 0)
            source.append({ name: "a", value: 1 })
            compare(values(proxy, data.role), ["a"])
            source.append({ name: "b", value: 1 })
            compare(values(proxy, data.role), ["a", "b"])
        }

        function test_expressionSorterReturnsNegativeNumber() {
            ignoreWarning(/tst_warnings.qml:\d+:\d+ : The expression returned a negative number/)
            failOnWarning(/.?/)
            const proxy = createTemporaryObject(differenceComponent, root)
            compare(proxy.count, 3)
            listModel.setProperty(0, "value", 4)
            listModel.setProperty(0, "value", 3)
        }

        function test_expressionSorterReturnsTruthyNumber() {
            failOnWarning(/.?/)
            const proxy = createTemporaryObject(truthyComponent, root)
            compare(values(proxy, "value"), [1, 2, 3])
        }
    }
}
