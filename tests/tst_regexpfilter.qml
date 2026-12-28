import QtQuick
import QtTest
import SortFilterProxyModel

Item {
    ListModel {
        id: dataModel
        ListElement { name: "file.txt" }
        ListElement { name: "FILE.TXT" }
        ListElement { name: "fileXtxt" }
        ListElement { name: "my file.txt" }
        ListElement { name: "image.png" }
    }

    SortFilterProxyModel {
        id: testModel
        sourceModel: dataModel
        filters: RegExpFilter {
            id: filter
            roleName: "name"
        }
    }

    TestCase {
        name: "RegExpFilterTests"

        function init() {
            filter.pattern = "";
            filter.syntax = RegExpFilter.RegExp;
            filter.caseSensitivity = Qt.CaseSensitive;
            filter.inverted = false;
        }

        function names() {
            var result = [];
            for (var i = 0; i < testModel.count; i++)
                result.push(testModel.get(i, "name"));
            return result;
        }

        function test_emptyPattern() {
            compare(testModel.count, dataModel.count);
        }

        function test_syntax_data() {
            return [
                { tag: "RegExp", syntax: RegExpFilter.RegExp, pattern: "^file.txt$",
                  expected: ["file.txt", "fileXtxt"] },
                { tag: "Wildcard", syntax: RegExpFilter.Wildcard, pattern: "*.txt",
                  expected: ["file.txt", "my file.txt"] },
                { tag: "FixedString", syntax: RegExpFilter.FixedString, pattern: "e.t",
                  expected: ["file.txt", "my file.txt"] }
            ];
        }

        function test_syntax(data) {
            filter.syntax = data.syntax;
            filter.pattern = data.pattern;
            compare(names(), data.expected);
        }

        function test_syntaxChange() {
            filter.pattern = "e.t";
            compare(names(), ["file.txt", "fileXtxt", "my file.txt"]);

            filter.syntax = RegExpFilter.FixedString;
            compare(names(), ["file.txt", "my file.txt"]);

            filter.syntax = RegExpFilter.RegExp;
            compare(names(), ["file.txt", "fileXtxt", "my file.txt"]);
        }

        function test_caseSensitivityToggle() {
            filter.pattern = "^file\\.";
            compare(names(), ["file.txt"]);

            filter.caseSensitivity = Qt.CaseInsensitive;
            compare(names(), ["file.txt", "FILE.TXT"]);

            filter.caseSensitivity = Qt.CaseSensitive;
            compare(names(), ["file.txt"]);
        }

        function test_inverted() {
            filter.pattern = "file";
            filter.inverted = true;
            compare(names(), ["FILE.TXT", "image.png"]);
        }
    }
}
