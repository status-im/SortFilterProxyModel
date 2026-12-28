#include <QAbstractItemModelTester>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QtTest>

#include <algorithm>
#include <memory>

#include "qqmlsortfilterproxymodel.h"
#include "signalrecorder.h"
#include "testmodel.h"

using qqsfpm::QQmlSortFilterProxyModel;

class TestSignals : public QObject
{
    Q_OBJECT

private:
    QQmlEngine m_engine;

    // The source model is available in QML as "source"
    std::unique_ptr<QObject> create(const QByteArray& qml, QObject* source = nullptr)
    {
        m_engine.rootContext()->setContextProperty(QStringLiteral("source"), source);
        QQmlComponent component(&m_engine);
        component.setData("import QtQml\nimport QtQml.Models\nimport SortFilterProxyModel\n" + qml, {});
        std::unique_ptr<QObject> object(component.create());
        if (!object)
            qWarning() << component.errors();
        return object;
    }

    static QStringList values(const QAbstractItemModel* model, const QByteArray& roleName)
    {
        const int role = model->roleNames().key(roleName, -1);
        QStringList result;
        for (int i = 0; i < model->rowCount(); ++i)
            result << model->index(i, 0).data(role).toString();
        return result;
    }

private Q_SLOTS:
    void filterChange_data()
    {
        QTest::addColumn<bool>("delayed");
        QTest::newRow("immediate") << false;
        QTest::newRow("delayed") << true;
    }

    void filterChange()
    {
        QFETCH(bool, delayed);

        TestModel source({"v"});
        for (int i = 0; i < 5; ++i)
            source.append({i});

        const auto object = create(R"(
            SortFilterProxyModel {
                property int minimum: 0
                sourceModel: source
                filters: RangeFilter { roleName: "v"; minimumValue: minimum }
                sorters: RoleSorter { roleName: "v" }
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        proxy->setDelayed(delayed);
        QCOMPARE(proxy->rowCount(), 5);

        QAbstractItemModelTester tester(proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(proxy);

        proxy->setProperty("minimum", 2);
        QCOMPARE(proxy->rowCount(), delayed ? 5 : 3);
        QCoreApplication::processEvents();
        QCOMPARE(values(proxy, "v"), QStringList({"2", "3", "4"}));

        proxy->setProperty("minimum", 1);
        QCoreApplication::processEvents();
        QCOMPARE(values(proxy, "v"), QStringList({"1", "2", "3", "4"}));

        QCOMPARE(recorder.events, QStringList({"removed 0-1", "inserted 0-0"}));
        QCOMPARE(recorder.rowCountChangesInLayoutChanged, 0);
    }

    // ListModel gets its roles with the first rows (QTBUG-57971)
    void firstInsertToEmptyListModel()
    {
        const auto object = create(R"(
            SortFilterProxyModel {
                sourceModel: ListModel {}
                sorters: RoleSorter { roleName: "v" }
                function fill() { sourceModel.append([{ v: 3 }, { v: 1 }, { v: 2 }]) }
            })");
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        QCOMPARE(proxy->rowCount(), 0);

        SignalRecorder recorder(proxy);
        QVERIFY(QMetaObject::invokeMethod(proxy, "fill"));

        QCOMPARE(values(proxy, "v"), QStringList({"1", "2", "3"}));
        QCOMPARE(recorder.events, QStringList({"reset"}));
    }

    void randomized_data()
    {
        QTest::addColumn<bool>("delayed");
        QTest::addColumn<int>("seed");

        // Fixed seeds keep the default run reproducible; set SFPM_TEST_SEEDS for a longer one
        const int seeds = qMax(5, qEnvironmentVariableIntValue("SFPM_TEST_SEEDS"));
        for (int seed = 0; seed < seeds; ++seed) {
            QTest::addRow("immediate, seed %d", seed) << false << seed;
            QTest::addRow("delayed, seed %d", seed) << true << seed;
        }
    }

    // Random changes of the source, the filter and the sorter; the content has to match a result
    // computed independently and QAbstractItemModelTester must not complain.
    void randomized()
    {
        QFETCH(bool, delayed);
        QFETCH(int, seed);

        QRandomGenerator generator(static_cast<quint32>(seed));
        const auto random = [&generator](int limit) { return generator.bounded(limit); };

        int nextId = 0;
        const auto newRow = [&] { return TestModel::Row{nextId++, random(20), 0}; };

        TestModel source({"id", "v", "other"});
        for (int i = 0; i < 30; ++i)
            source.append(newRow());

        const auto object = create(R"(
            SortFilterProxyModel {
                property int minimum: 0
                property bool ascending: true
                sourceModel: source
                filters: RangeFilter { roleName: "v"; minimumValue: minimum }
                sorters: [
                    RoleSorter { roleName: "v"; ascendingOrder: ascending },
                    RoleSorter { roleName: "id" }
                ]
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        proxy->setDelayed(delayed);

        QAbstractItemModelTester tester(proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);

        int minimum = 0;
        bool ascending = true;

        const auto changeFilter = [&] {
            minimum = random(10);
            proxy->setProperty("minimum", minimum);
        };
        const auto changeSorter = [&] {
            ascending = !ascending;
            proxy->setProperty("ascending", ascending);
        };
        const auto expectedIds = [&] {
            QList<TestModel::Row> rows;
            for (const TestModel::Row& row : source.rows()) {
                if (row.at(1).toInt() >= minimum)
                    rows << row;
            }
            std::sort(rows.begin(), rows.end(), [&](const TestModel::Row& a, const TestModel::Row& b) {
                const int left = a.at(1).toInt();
                const int right = b.at(1).toInt();
                if (left != right)
                    return ascending ? left < right : left > right;
                return a.at(0).toInt() < b.at(0).toInt();
            });
            QStringList ids;
            for (const TestModel::Row& row : std::as_const(rows))
                ids << row.at(0).toString();
            return ids;
        };

        for (int step = 0; step < 200; ++step) {
            const int count = source.rowCount();
            const int row = count > 0 ? random(count) : -1;
            const int operation = random(9);

            if (operation == 0) {
                source.insert(random(count + 1), newRow());
            } else if (operation == 1 && row >= 0) {
                source.remove(row);
            } else if (operation == 2 && row >= 0) {
                source.move(row, random(count + 1));
            } else if (operation == 3 && row >= 0) {
                const int value = random(20);
                source.set(row, "v", value, random(2) == 0);
            } else if (operation == 4 && row >= 0) {
                source.set(row, "other", step);
            } else if (operation == 5) {
                changeFilter();
            } else if (operation == 6) {
                changeSorter();
            } else if (operation == 7) {
                changeFilter();
                changeSorter();
            } else if (operation == 8 && random(10) == 0) {
                QList<TestModel::Row> rows;
                for (int i = 0; i < 20; ++i)
                    rows << newRow();
                source.reset(rows);
            }

            // In delayed mode let changes pile up, the proxy is only up to date after the events
            if (delayed && random(3) != 0)
                continue;
            QCoreApplication::processEvents();

            QVERIFY2(!QTest::currentTestFailed(), qPrintable(QStringLiteral("step %1, operation %2").arg(step).arg(operation)));
            const QStringList ids = values(proxy, "id");
            const QStringList expected = expectedIds();
            QVERIFY2(ids == expected, qPrintable(QStringLiteral("step %1, operation %2: got %3, expected %4")
                .arg(step).arg(operation).arg(ids.join(','), expected.join(','))));
        }
    }
};

QTEST_GUILESS_MAIN(TestSignals)

#include "tst_signals.moc"
