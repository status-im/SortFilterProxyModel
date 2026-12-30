#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QtTest>

#include <memory>

#include "qqmlsortfilterproxymodel.h"
#include "testmodel.h"

using qqsfpm::QQmlSortFilterProxyModel;

class BenchSortFilterProxyModel : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void init()
    {
        QFETCH(int, rows);

        // The same content in every run
        QRandomGenerator generator(42);
        QList<TestModel::Row> content;
        content.reserve(rows);
        for (int i = 0; i < rows; ++i)
            content.append({i, generator.bounded(1000000), QString("name %1").arg(generator.bounded(100000)), i % 3});

        m_source = std::make_unique<TestModel>(QStringList({"id", "value", "name", "group"}));
        m_source->reset(content);
    }

    void cleanup()
    {
        m_proxy.reset();
        m_source.reset();
    }

    // Change of a property that a filter, sorter or proxy role depends on
    void propertyChange_data()
    {
        QTest::addColumn<QByteArray>("items");
        QTest::addColumn<int>("rows");

        const auto addRows = [] (const char* name, const QByteArray& items, const QList<int>& sizes) {
            for (int size : sizes)
                QTest::addRow("%s, %d rows", name, size) << items << size;
        };
        const QList<int> sizes = {100, 1000, 10000};

        const QList<int> sizesWithLarge = {100, 1000, 10000, 100000};
        // Pauses of the JavaScript engine disturb the cases with few iterations
        const QList<int> expressionSizes = {100, 1000};

        addRows("RoleSorter", R"(sorters: RoleSorter { roleName: "value"; ascendingOrder: toggle })", sizes);
        addRows("3 RoleSorters", R"(sorters: [
            RoleSorter { roleName: "group"; ascendingOrder: toggle },
            RoleSorter { roleName: "value" },
            RoleSorter { roleName: "id" }
        ])", sizes);
        addRows("StringSorter", R"(sorters: StringSorter { roleName: "name"; ascendingOrder: toggle })", sizes);
        addRows("ExpressionSorter", R"(sorters: ExpressionSorter {
            expression: toggle ? modelLeft.value < modelRight.value : modelLeft.value > modelRight.value
        })", expressionSizes);
        addRows("KeySorter", R"(sorters: KeySorter { key: toggle ? model.value : -model.value })", sizes);
        addRows("KeySorter, strings", R"(sorters: KeySorter { key: toggle ? model.name : model.name + " " })", sizes);
        addRows("3 KeySorters", R"(sorters: [
            KeySorter { key: toggle ? model.group : -model.group },
            KeySorter { key: model.value },
            KeySorter { key: model.id }
        ])", sizes);
        addRows("ValueFilter", R"(filters: ValueFilter { roleName: "group"; value: toggle ? 0 : 1 })", sizes);
        addRows("RegExpFilter", R"(filters: RegExpFilter { roleName: "name"; pattern: toggle ? "1" : "2" })", sizes);
        addRows("ExpressionFilter", R"(filters: ExpressionFilter { expression: model.value < (toggle ? 400000 : 500000) })", expressionSizes);
        addRows("ValueFilter and RoleSorter", R"(
            filters: ValueFilter { roleName: "group"; value: toggle ? 0 : 1; inverted: true }
            sorters: RoleSorter { roleName: "value" }
        )", sizesWithLarge);
        addRows("Delayed ValueFilter and RoleSorter", R"(
            delayed: true
            filters: ValueFilter { roleName: "group"; value: toggle ? 0 : 1; inverted: true }
            sorters: RoleSorter { roleName: "value"; ascendingOrder: toggle }
        )", sizesWithLarge);
        addRows("JoinRole with ValueFilter and RoleSorter", R"(
            proxyRoles: JoinRole { name: "joined"; roleNames: ["group"]; separator: toggle ? "" : "-" }
            filters: ValueFilter { roleName: "joined"; value: "1"; inverted: true }
            sorters: RoleSorter { roleName: "value" }
        )", sizesWithLarge);
        addRows("JoinRole changing the filtered rows", R"(
            proxyRoles: JoinRole { name: "joined"; roleNames: toggle ? ["group"] : ["id"] }
            filters: ValueFilter { roleName: "joined"; value: "1"; inverted: true }
            sorters: RoleSorter { roleName: "value" }
        )", sizesWithLarge);
    }

    void propertyChange()
    {
        QFETCH(QByteArray, items);
        createProxy(items);

        bool toggle = false;
        QBENCHMARK {
            toggle = !toggle;
            m_proxy->setProperty("toggle", toggle);
            if (m_proxy->delayed())
                QCoreApplication::processEvents();
            m_proxy->rowCount();
        }
    }

    void rowChange_data()
    {
        QTest::addColumn<QByteArray>("sorter");
        QTest::addColumn<int>("rows");
        for (const char* sorter : {"RoleSorter { roleName: \"value\" }", "KeySorter { key: model.value }"}) {
            for (int size : {100, 1000, 10000})
                QTest::addRow("%s, %d rows", QByteArray(sorter).split(' ').first().constData(), size) << QByteArray(sorter) << size;
        }
    }

    // Change of the sorted role in one source row
    void rowChange()
    {
        QFETCH(QByteArray, sorter);
        QFETCH(int, rows);
        createProxy(R"(
            filters: ValueFilter { roleName: "group"; value: 0; inverted: true }
            sorters: )" + sorter);

        QRandomGenerator generator(42);
        int row = 0;
        QBENCHMARK {
            row = (row + 7919) % rows;
            m_source->set(row, "value", generator.bounded(1000000));
        }
    }

    void sourceChange_data()
    {
        QTest::addColumn<QByteArray>("sorter");
        QTest::addColumn<bool>("move");
        QTest::addColumn<int>("rows");

        for (const char* sorter : {"RoleSorter { roleName: \"value\" }", "StringSorter { roleName: \"name\" }", "KeySorter { key: model.value }"}) {
            const QByteArray name = QByteArray(sorter).split(' ').first();
            for (int size : {100, 1000, 10000}) {
                QTest::addRow("%s, reset, %d rows", name.constData(), size) << QByteArray(sorter) << false << size;
                QTest::addRow("%s, move, %d rows", name.constData(), size) << QByteArray(sorter) << true << size;
            }
        }
    }

    // Changes of the source after which QSortFilterProxyModel sorts all rows again
    void sourceChange()
    {
        QFETCH(QByteArray, sorter);
        QFETCH(bool, move);
        QFETCH(int, rows);
        createProxy("sorters: " + sorter);

        const QList<TestModel::Row> content = m_source->rows();
        QBENCHMARK {
            if (move)
                m_source->move(0, rows);
            else
                m_source->reset(content);
            m_proxy->rowCount();
        }
    }

    void data_data()
    {
        QTest::addColumn<QByteArray>("role");
        QTest::addColumn<int>("rows");
        QTest::newRow("source role, 1000 rows") << QByteArray("value") << 1000;
        QTest::newRow("JoinRole, 1000 rows") << QByteArray("joined") << 1000;
        QTest::newRow("ExpressionRole, 1000 rows") << QByteArray("computed") << 1000;
    }

    // Reading of one role of all rows
    void data()
    {
        QFETCH(QByteArray, role);
        QFETCH(int, rows);
        createProxy(R"(proxyRoles: [
            JoinRole { name: "joined"; roleNames: ["name", "group"] },
            ExpressionRole { name: "computed"; expression: model.value }
        ])");

        const int roleId = m_proxy->roleNames().key(role);
        QBENCHMARK {
            for (int i = 0; i < rows; ++i)
                m_proxy->index(i, 0).data(roleId);
        }
    }

    void creation_data()
    {
        QTest::addColumn<QByteArray>("items");
        QTest::addColumn<int>("rows");
        QTest::newRow("no items") << QByteArray() << 1;
        QTest::newRow("ExpressionFilter") << QByteArray("filters: ExpressionFilter { expression: model.value >= 0 }") << 1;
        QTest::newRow("ExpressionRole") << QByteArray("proxyRoles: ExpressionRole { name: \"computed\"; expression: model.value }") << 1;
        QTest::newRow("KeySorter") << QByteArray("sorters: KeySorter { key: model.value }") << 1;
    }

    // Creation of a proxy, for example in each delegate of a view
    void creation()
    {
        QFETCH(QByteArray, items);
        createProxy(items);
        QBENCHMARK {
            std::unique_ptr<QObject> proxy(m_component->create());
        }
    }

private:
    static void addSizes()
    {
        QTest::addColumn<int>("rows");
        for (int size : {100, 1000, 10000})
            QTest::addRow("%d rows", size) << size;
    }

    void createProxy(const QByteArray& items)
    {
        m_engine.rootContext()->setContextProperty("source", m_source.get());
        m_component = std::make_unique<QQmlComponent>(&m_engine);
        m_component->setData(R"(
            import SortFilterProxyModel
            SortFilterProxyModel {
                property bool toggle: false
                sourceModel: source
                )" + items + "}", {});
        m_proxy.reset(qobject_cast<QQmlSortFilterProxyModel*>(m_component->create()));
        QVERIFY2(m_proxy, qPrintable(m_component->errorString()));
        QVERIFY(m_proxy->rowCount() > 0);
    }

    QQmlEngine m_engine;
    std::unique_ptr<TestModel> m_source;
    std::unique_ptr<QQmlComponent> m_component;
    std::unique_ptr<QQmlSortFilterProxyModel> m_proxy;
};

QTEST_GUILESS_MAIN(BenchSortFilterProxyModel)

#include "bench_sortfilterproxymodel.moc"
