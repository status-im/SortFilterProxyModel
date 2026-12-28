import QtQuick 2.0
import QtQml 2.2
import QtTest 1.1
import SortFilterProxyModel 0.2

Item {
    ListModel {
        id: testModel
        ListElement{role1: 1; role2: 1}
        ListElement{role1: 2; role2: 1}
        ListElement{role1: 3; role2: 2}
        ListElement{role1: 4; role2: 2}
    }
    ListModel {
        id: noRolesFirstTestModel_1
        function initModel() {
            append({role1: 1, role2: 1 })
            append({role1: 2, role2: 1 })
            append({role1: 3, role2: 2 })
            append({role1: 4, role2: 2 })
        }
    }
    ListModel {
        id: noRolesFirstTestModel_2
        function initModel() {
            append({role1: 3, role2: 2 })
            append({role1: 4, role2: 2 })
        }
    }
    ListModel {
        id: noRolesFirstTestModel_3
        function initModel() {
            append({role1: 3, role2: 2 })
            append({role1: 4, role2: 2 })
        }
    }
    SortFilterProxyModel {
        id: testProxyModel
        property string tag: "testProxyModel"
        sourceModel: testModel
        filterRoleName: "role2"
        filterValue: 2
        property var expectedData: ([{role1: 3, role2: 2}, {role1: 4, role2: 2}])
    }
    SortFilterProxyModel {
        id: noRolesFirstTestProxyModel
        property string tag: "noRolesFirstTestProxyModel"
        sourceModel: noRolesFirstTestModel_1
        filterRoleName: "role2"
        filterValue: 2
        property var expectedData: ([{role1: 3, role2: 2}, {role1: 4, role2: 2}])
    }
    SortFilterProxyModel {
        id: noRolesFirstTestProxyModelWithProxyRoles
        property string tag: "noRolesFirstTestProxyModelWithProxyRoles"
        sourceModel: noRolesFirstTestModel_2
        property var expectedData: ([{role1: 3, role2: 2, proxyRole: 42}, {role1: 4, role2: 2, proxyRole: 42}])

        proxyRoles: ExpressionRole {
            name: "proxyRole"
            expression: 42
        }
    }
    SortFilterProxyModel {
        id: noRolesFirstTestProxyModelWithProxyRolesNested
        property string tag: "noRolesFirstTestProxyModelWithProxyRolesNested"

        property var nested: SortFilterProxyModel {
            id: nested

            function initModel() {
                sourceModel.initModel();
            }

            sourceModel: noRolesFirstTestModel_3

            proxyRoles: ExpressionRole {
                name: "proxyRole"
                expression: 42
            }
        }

        sourceModel: nested
        property var expectedData: ([{role1: 3, role2: 2, proxyRole: 42}, {role1: 4, role2: 2, proxyRole: 42}])
    }
    ListModel {
        id: stringModel
        ListElement { name: "banana"; value: 3 }
        ListElement { name: "apple"; value: 1 }
        ListElement { name: "cherry"; value: 2 }
        ListElement { name: "apricot"; value: 4 }
    }
    Component {
        id: stringProxyComponent
        SortFilterProxyModel {
            sourceModel: stringModel
        }
    }
    TestCase {
        name: "BuiltinsFilterTests"
        function test_filterValue_data() {
            return [testProxyModel, noRolesFirstTestProxyModel,
                    noRolesFirstTestProxyModelWithProxyRoles,
                    noRolesFirstTestProxyModelWithProxyRolesNested];
        }

        function test_filterValue(proxyModel) {
            if (proxyModel.sourceModel.initModel)
                proxyModel.sourceModel.initModel()
            var data = [];
            for (var i = 0; i < proxyModel.count; i++)
                data.push(proxyModel.get(i));

            compare(data, proxyModel.expectedData);
        }

        function names(proxyModel) {
            var result = [];
            for (var i = 0; i < proxyModel.count; i++)
                result.push(proxyModel.get(i, "name"));
            return result;
        }

        function test_filterPattern() {
            var proxyModel = createTemporaryObject(stringProxyComponent, this,
                                                   { filterRoleName: "name", filterPattern: "^ap" });
            compare(names(proxyModel), ["apple", "apricot"]);

            proxyModel.filterPattern = "an|ch";
            compare(names(proxyModel), ["banana", "cherry"]);

            proxyModel.filterPattern = "";
            compare(names(proxyModel), ["banana", "apple", "cherry", "apricot"]);
        }

        function test_filterRoleNameChange() {
            var proxyModel = createTemporaryObject(stringProxyComponent, this,
                                                   { filterRoleName: "name", filterPattern: "3" });
            compare(names(proxyModel), []);

            proxyModel.filterRoleName = "value";
            compare(names(proxyModel), ["banana"]);
        }

        function test_sortRoleName() {
            var proxyModel = createTemporaryObject(stringProxyComponent, this, { sortRoleName: "name" });
            compare(names(proxyModel), ["apple", "apricot", "banana", "cherry"]);

            proxyModel.sortRoleName = "value";
            compare(names(proxyModel), ["apple", "cherry", "banana", "apricot"]);

            proxyModel.ascendingSortOrder = false;
            compare(names(proxyModel), ["apricot", "banana", "cherry", "apple"]);
        }
    }
}
