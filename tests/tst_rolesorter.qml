import QtQuick 2.0
import SortFilterProxyModel 0.2
import QtQml.Models 2.2
import QtTest 1.1

Item {
    property list<RoleSorter> sorters: [
        RoleSorter {
            property string tag: "intRole"
            property var expectedValues: [1, 2, 3, 4, 5]
            roleName: "intRole"
        },
        RoleSorter {
            property string tag: "intRoleDescending"
            property var expectedValues: [5, 4, 3, 2, 1]
            roleName: "intRole"
            sortOrder: Qt.DescendingOrder
        },
        RoleSorter {
            property string tag: "stringRole"
            property var expectedValues: ["a", "b", "c", "d", "e"]
            roleName: "stringRole"
        },
        RoleSorter {
            property string tag: "stringRoleDescending"
            property var expectedValues: ["e", "d", "c", "b", "a"]
            roleName: "stringRole"
            sortOrder: Qt.DescendingOrder
        },
        RoleSorter {
            property string tag: "mixedCaseStringRole"
            property var expectedValues: ["A", "C", "D", "b", "e"]
            roleName: "mixedCaseStringRole"
        }
    ]

    ListModel {
        id: dataModel
        ListElement { intRole: 5; stringRole: "c"; mixedCaseStringRole: "C" }
        ListElement { intRole: 3; stringRole: "e"; mixedCaseStringRole: "e" }
        ListElement { intRole: 1; stringRole: "d"; mixedCaseStringRole: "D" }
        ListElement { intRole: 2; stringRole: "a"; mixedCaseStringRole: "A" }
        ListElement { intRole: 4; stringRole: "b"; mixedCaseStringRole: "b" }
    }

    SortFilterProxyModel {
        id: testModel
        sourceModel: dataModel
    }

    ListModel {
        id: missingValuesModel
        dynamicRoles: true
    }

    SortFilterProxyModel {
        id: missingValuesProxy
        sourceModel: missingValuesModel
        sorters: RoleSorter {
            id: missingValuesSorter
            roleName: "value"
        }
    }

    TestCase {
        name: "RoleSorterTests"

        function test_roleSorters_data() {
            return sorters;
        }

        function test_roleSorters(sorter) {
            testModel.sorters = sorter;

            verify(testModel.count === sorter.expectedValues.length,
                   "Expected count " + sorter.expectedValues.length + ", actual count: " + testModel.count);
            let actualValues = [];
            for (var i = 0; i < testModel.count; i++) {
                actualValues.push(testModel.get(i, sorter.roleName));
            }
            compare(actualValues, sorter.expectedValues);
        }

        function test_missingValues_data() {
            const manyRows = []
            const manyIds = []
            for (let i = 0; i < 100; ++i) {
                manyRows.push(i % 3 ? 100 - i : undefined)
                if (i % 3)
                    manyIds.unshift(i)
            }
            for (let j = 0; j < 100; j += 3)
                manyIds.push(j)

            return [
                { tag: "undefined", values: [5, undefined, 3, 4, undefined, 1, 2], sorted: [5, 6, 2, 3, 0, 1, 4] },
                { tag: "null", values: [5, null, 3, 4], sorted: [2, 3, 0, 1] },
                { tag: "NaN", values: [5, NaN, 3.5, 4], sorted: [2, 3, 0, 1] },
                { tag: "strings", values: ["b", undefined, "c", "", "a"], sorted: [3, 4, 0, 2, 1] },
                { tag: "dates", values: [new Date(2026, 1, 1), undefined, new Date(2025, 1, 1)], sorted: [2, 0, 1] },
                { tag: "all", values: [undefined, null, NaN], sorted: [0, 1, 2] },
                { tag: "many rows", values: manyRows, sorted: manyIds }
            ]
        }

        // Rows without a value are last, in the order of the source
        function test_missingValues(data) {
            const ids = () => {
                const result = []
                for (let i = 0; i < missingValuesProxy.count; ++i)
                    result.push(missingValuesProxy.get(i, "id"))
                return result
            }
            missingValuesProxy.sourceModel = null
            missingValuesModel.clear()
            data.values.forEach((value, id) => missingValuesModel.append({ id: id, value: value }))
            missingValuesProxy.sourceModel = missingValuesModel

            missingValuesSorter.sortOrder = Qt.AscendingOrder
            compare(ids(), data.sorted)

            const isMissing = id => data.values[id] === undefined || data.values[id] === null || Number.isNaN(data.values[id])
            missingValuesSorter.sortOrder = Qt.DescendingOrder
            compare(ids(), data.sorted.filter(isMissing).concat(data.sorted.filter(id => !isMissing(id)).reverse()))
        }
    }
}
