#include <memory>

#include "proxytest.h"

// Expressions of filters, sorters and proxy roles
class TestExpressions : public ProxyTest
{
    Q_OBJECT

private Q_SLOTS:
    void expressionReadsUsedRoles_data()
    {
        QTest::addColumn<QByteArray>("item");
        QTest::addColumn<int>("reads");

        QTest::newRow("filter, model") << QByteArray("filters: ExpressionFilter { expression: model.a > 0 && model.a < 9 }") << 3;
        QTest::newRow("filter, name") << QByteArray("filters: ExpressionFilter { expression: a > 0 && a < 9 }") << 3;
        QTest::newRow("filter, no role") << QByteArray("filters: ExpressionFilter { expression: index >= 0 }") << 0;
        // One comparison of 2 rows evaluates the expression for both orders
        QTest::newRow("sorter") << QByteArray("filters: IndexFilter { maximumIndex: 1 } sorters: ExpressionSorter { expression: modelLeft.a < modelRight.a && false }") << 2;
    }

    // Reading a role can be slow, so an expression reads only what it uses, once
    void expressionReadsUsedRoles()
    {
        QFETCH(QByteArray, item);
        QFETCH(int, reads);

        ReadingModel source({"a", "b", "c"});
        for (int i = 1; i <= 3; ++i)
            source.append({i, i, i});
        const auto object = create("SortFilterProxyModel { sourceModel: source; " + item + "}", &source);
        QVERIFY(object);
        QCOMPARE(source.reads, reads);
    }

    void expressionValues_data()
    {
        QTest::addColumn<QString>("expression");
        QTest::addColumn<QVariant>("expected");

        const QVariantMap row{{"a", 7}, {"b", QVariantList{1, 2}}, {"index", 0}, {"name", "x"}, {"result", QVariant()}};
        QTest::newRow("role") << "model.a" << QVariant(7);
        QTest::newRow("name") << "a" << QVariant(7);
        QTest::newRow("name of a property of the item") << "name" << QVariant("x");
        QTest::newRow("index") << "model.index + index" << QVariant(0);
        QTest::newRow("unknown role") << "typeof model.unknown" << QVariant("undefined");
        QTest::newRow("unknown name") << "typeof unknown" << QVariant("undefined");
        QTest::newRow("own role") << "typeof model.result" << QVariant("undefined");
        QTest::newRow("list") << "model.b.length + b[1]" << QVariant(4);
        QTest::newRow("keys") << "Object.keys(model).join()" << QVariant("a,b,index,name,result");
        QTest::newRow("JSON") << "JSON.stringify(model)" << QVariant(R"({"a":7,"b":[1,2],"index":0,"name":"x"})");
        QTest::newRow("assigned role") << "(function() { model.a = 5; return model.a })()" << QVariant(7);
        QTest::newRow("assigned name") << "(function() { a = 5; return a })()" << QVariant(7);
        QTest::newRow("added role") << "(function() { model.added = 5; return typeof model.added })()" << QVariant("undefined");
        QTest::newRow("deleted role") << "(function() { delete model.a; return model.a })()" << QVariant(7);
        QTest::newRow("model") << "model" << QVariant(row);
        // The names of the implementation must not hide the ones outside
        QTest::newRow("outer names") << "read + current + object" << QVariant("outer");
    }

    void expressionValues()
    {
        QFETCH(QString, expression);
        QFETCH(QVariant, expected);

        TestModel source({"a", "b", "name"});
        source.append({7, QVariantList{1, 2}, "x"});
        source.append({2, QVariantList{}, "y"});
        const auto object = create(QString(R"(
            QtObject {
                property string read: "ou"
                property string current: "te"
                property string object: "r"
                property QtObject proxy: SortFilterProxyModel {
                    sourceModel: source
                    proxyRoles: ExpressionRole { name: "result"; expression: %1 }
                }
            })").arg(expression).toUtf8(), &source);
        QVERIFY(object);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object->property("proxy").value<QObject*>());
        const QVariant result = proxy->get(0, "result");
        proxy->get(1, "result"); // must not change the first result
        QCOMPARE(result, expected);
    }

    // The values have to be the same as in an object given to QML
    void expressionValueTypes_data()
    {
        QTest::addColumn<QVariant>("value");
        QTest::newRow("url") << QVariant(QUrl("http://example.com/path"));
        QTest::newRow("date") << QVariant(QDateTime(QDate(2020, 1, 2), QTime(3, 4), QTimeZone::UTC));
        QTest::newRow("point") << QVariant(QPointF(1, 2));
        QTest::newRow("list") << QVariant(QVariantList{1, "b"});
        QTest::newRow("string list") << QVariant(QStringList{"a", "b"});
        QTest::newRow("map") << QVariant(QVariantMap{{"k", 1}});
        QTest::newRow("null") << QVariant::fromValue(nullptr);
        QTest::newRow("object") << QVariant::fromValue<QObject*>(this);
    }

    void expressionValueTypes()
    {
        QFETCH(QVariant, value);

        TestModel source({"v"});
        source.append({value});
        m_engine.rootContext()->setContextProperty("expected", QVariantMap{{"v", value}});
        const auto object = create(R"(
            QtObject {
                function describe(value) {
                    return [typeof value, value === null, Array.isArray(value), value instanceof Date, String(value),
                            JSON.stringify(value && value.objectName === undefined ? value : 0),
                            value ? value.host : "", value ? value.x : "", value ? value.length : ""].join()
                }
                property string expectedResult: describe(expected.v)
                property QtObject proxy: SortFilterProxyModel {
                    sourceModel: source
                    proxyRoles: ExpressionRole { name: "result"; expression: describe(model.v) }
                }
            })", &source);
        QVERIFY(object);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object->property("proxy").value<QObject*>());
        QCOMPARE(proxy->get(0, "result").toString(), object->property("expectedResult").toString());
    }

    void listsKeptByExpression_data()
    {
        QTest::addColumn<QVariant>("first");
        QTest::addColumn<QVariant>("second");
        QTest::newRow("variant list") << QVariant(QVariantList{1, 2}) << QVariant(QVariantList{3, 4});
        QTest::newRow("string list") << QVariant(QStringList{"1", "2"}) << QVariant(QStringList{"3", "4"});
        QTest::newRow("int list") << QVariant::fromValue(QList<int>{1, 2}) << QVariant::fromValue(QList<int>{3, 4});
    }

    // A list read from a row does not change when the expression is evaluated for another one
    void listsKeptByExpression()
    {
        QFETCH(QVariant, first);
        QFETCH(QVariant, second);

        TestModel source({"v"});
        source.append({first});
        source.append({second});
        const auto object = create(R"(
            QtObject {
                property var lists: ({})
                function keep(row, list) {
                    lists[row] = list
                    return row
                }
                function keptLists() { return lists[0].join() + ";" + lists[1].join() }
                property QtObject proxy: SortFilterProxyModel {
                    sourceModel: source
                    proxyRoles: ExpressionRole { name: "result"; expression: keep(model.index, model.v) }
                }
            })", &source);
        QVERIFY(object);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object->property("proxy").value<QObject*>());
        QCOMPARE(values(proxy, "result"), QStringList({"0", "1"}));
        QVariant kept;
        QVERIFY(QMetaObject::invokeMethod(object.get(), "keptLists", Q_RETURN_ARG(QVariant, kept)));
        QCOMPARE(kept.toString(), "1,2;3,4");
    }

    void expressionRoleNames_data()
    {
        QTest::addColumn<QString>("name");
        // Members of the proxy role, of every QObject and of every JavaScript object, words of JavaScript
        for (const char* name : {"name", "names", "data", "invalidate", "objectName", "destroyed", "deleteLater", "destroy", "toString",
                                 "constructor", "hasOwnProperty", "valueOf", "toLocaleString", "isPrototypeOf", "propertyIsEnumerable",
                                 "Math", "Qt", "console", "parent", "Text", "p0", "read", "row", "reader", "length", "a b", "0"})
            QTest::newRow(name) << QString(name);
    }

    // Roles can have the names of other things that an expression can use
    void expressionRoleNames()
    {
        QFETCH(QString, name);
        TestModel source({"id", name});
        source.append({1, "one"});
        source.append({2, "two"});

        const bool identifier = !name.contains(' ') && name != "0";
        const auto object = create(QStringLiteral(R"(
            SortFilterProxyModel {
                sourceModel: source
                proxyRoles: [
                    ExpressionRole { name: "result"; expression: model["%1"] },
                    ExpressionRole { name: "bareResult"; expression: %2 }
                ]
            })").arg(name, identifier ? name : QStringLiteral("model.id")).toUtf8(), &source);
        QVERIFY(object);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        for (int i = 0; i < 2; ++i) { // the engine looks up a name differently after the first time
            QCOMPARE(values(proxy, "result"), QStringList({"one", "two"}));
            QCOMPARE(values(proxy, "bareResult"), identifier ? QStringList({"one", "two"}) : QStringList({"1", "2"}));
        }
    }

    // The objects with the row data are shared by the expressions
    void nestedExpressions()
    {
        TestModel source({"v"});
        source.append({1});
        source.append({2});
        const auto object = create(R"(
            SortFilterProxyModel {
                sourceModel: source
                proxyRoles: [
                    ExpressionRole { name: "x"; expression: v * 10 + index },
                    ExpressionRole { name: "y"; expression: model.x + v + index },
                    ExpressionRole { name: "z"; expression: "" + index + v + y + model.v + model.index }
                ]
                filters: ExpressionFilter { expression: model.z !== "" && v > 0 }
                sorters: ExpressionSorter {
                    expression: modelLeft.y > modelRight.y && modelLeft.v > modelRight.v && modelLeft.index > modelRight.index
                }
            })", &source);
        QVERIFY(object);
        QCOMPARE(values(qobject_cast<QQmlSortFilterProxyModel*>(object.get()), "z"), QStringList({"122421", "011110"}));
    }

    // Role names of a model can change with a reset
    void expressionAfterRoleNamesChange()
    {
        TestModel source({"a"});
        source.append({1});
        const auto object = create(R"(
            SortFilterProxyModel {
                sourceModel: source
                proxyRoles: ExpressionRole { name: "result"; expression: "" + model.a + model.b + typeof b }
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        QCOMPARE(values(proxy, "result"), QStringList("1undefinedundefined"));
        source.reset({"b", "a"}, {{2, 3}});
        QCOMPARE(values(proxy, "result"), QStringList("32number"));
    }

    // The shared objects belong to the engine
    void expressionsOfManyEngines()
    {
        TestModel source({"v"});
        source.append({1});
        for (int i = 0; i < 3; ++i) {
            auto engine = std::make_unique<QQmlEngine>();
            engine->rootContext()->setContextProperty("source", &source);
            QQmlComponent component(engine.get());
            component.setData(R"(
                import SortFilterProxyModel
                SortFilterProxyModel {
                    sourceModel: source
                    proxyRoles: ExpressionRole { name: "result"; expression: model.v + v }
                })", {});
            const std::unique_ptr<QObject> object(component.create());
            auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
            QVERIFY(proxy);
            QCOMPARE(proxy->get(0, "result"), QVariant(2));
            if (i == 1)
                engine.reset(); // before the proxy
            proxy->rowCount();
            proxy->get(0, "result");
        }
    }
};

QTEST_GUILESS_MAIN(TestExpressions)

#include "tst_expressions.moc"
