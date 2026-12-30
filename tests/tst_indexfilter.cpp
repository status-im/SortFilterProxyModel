#include <QAbstractItemModelTester>
#include <QRandomGenerator>

#include <utility>

#include "filters/filter.h"
#include "filters/indexfilter.h"
#include "proxyroles/proxyrole.h"
#include "proxytest.h"
#include "signalrecorder.h"
#include "sorters/sorter.h"

// IndexFilter when source rows are added and removed
class TestIndexFilter : public ProxyTest
{
    Q_OBJECT

private:
    enum ContainerAction { Append, Remove, Clear };

    static void apply(ContainerAction action, QObject* container, QObject* item)
    {
        if (auto* filter = qobject_cast<qqsfpm::Filter*>(item)) {
            auto* filters = qobject_cast<qqsfpm::FilterContainer*>(container);
            action == Append ? filters->appendFilter(filter)
                             : action == Remove ? filters->removeFilter(filter) : filters->clearFilters();
        } else if (auto* sorter = qobject_cast<qqsfpm::Sorter*>(item)) {
            auto* sorters = qobject_cast<qqsfpm::SorterContainer*>(container);
            action == Append ? sorters->appendSorter(sorter)
                             : action == Remove ? sorters->removeSorter(sorter) : sorters->clearSorters();
        } else if (auto* proxyRole = qobject_cast<qqsfpm::ProxyRole*>(item)) {
            auto* proxyRoles = qobject_cast<qqsfpm::ProxyRoleContainer*>(container);
            action == Append ? proxyRoles->appendProxyRole(proxyRole)
                             : action == Remove ? proxyRoles->removeProxyRole(proxyRole) : proxyRoles->clearProxyRoles();
        }
    }

private Q_SLOTS:
    void indexFilterRowChanges_data()
    {
        QTest::addColumn<QVariant>("minimum");
        QTest::addColumn<QVariant>("maximum");
        QTest::addColumn<bool>("inverted");

        QTest::newRow("window") << QVariant(1) << QVariant(3) << false;
        QTest::newRow("window, inverted") << QVariant(1) << QVariant(3) << true;
        QTest::newRow("only minimum") << QVariant(2) << QVariant() << false;
        QTest::newRow("only maximum") << QVariant() << QVariant(2) << false;
        QTest::newRow("last rows") << QVariant(-2) << QVariant() << false;
        QTest::newRow("without the last row") << QVariant() << QVariant(-2) << false;
        QTest::newRow("mixed") << QVariant(1) << QVariant(-2) << false;
        QTest::newRow("no bounds") << QVariant() << QVariant() << false;
    }

    // The accepted positions stay the same when rows are added or removed anywhere in the source
    void indexFilterRowChanges()
    {
        QFETCH(QVariant, minimum);
        QFETCH(QVariant, maximum);
        QFETCH(bool, inverted);

        TestModel source({"id"});
        int nextId = 0;
        for (int i = 0; i < 6; ++i)
            source.append({nextId++});

        qqsfpm::IndexFilter filter;
        filter.setMinimumIndex(minimum);
        filter.setMaximumIndex(maximum);
        filter.setInverted(inverted);

        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&source);

        const auto expected = [&] {
            const auto bound = [&] (const QVariant& value, int unset) {
                return !value.isValid() ? unset : value.toInt() < 0 ? source.rowCount() + value.toInt() : value.toInt();
            };
            QStringList ids;
            for (int i = 0; i < source.rowCount(); ++i) {
                const bool inside = i >= bound(minimum, 0) && i <= bound(maximum, source.rowCount());
                if (inside != inverted)
                    ids << source.rows().at(i).at(0).toString();
            }
            return ids;
        };
        QCOMPARE(values(&proxy, "id"), expected());

        QAbstractItemModelTester tester(&proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(&proxy);

        for (int row = 0; row <= source.rowCount(); ++row) {
            source.insert(row, {nextId++});
            QCOMPARE(values(&proxy, "id"), expected());
            source.remove(row);
            QCOMPARE(values(&proxy, "id"), expected());
        }

        QRandomGenerator generator(1);
        for (int step = 0; step < 100; ++step) {
            const int count = source.rowCount();
            if (count > 0 && generator.bounded(2) == 0)
                source.remove(generator.bounded(count));
            else
                source.insert(generator.bounded(count + 1), {nextId++});
            QCOMPARE(values(&proxy, "id"), expected());
        }
        QCOMPARE(recorder.rowCountChangesInLayoutChanged, 0);
    }

    void indexFilterInContainer_data()
    {
        QTest::addColumn<QByteArray>("container");
        for (const char* container : {"allOf", "filterSorter", "filterRole", "switchRole"})
            QTest::newRow(container) << QByteArray(container);
    }

    // Filters are used not only by the proxy itself, and can be added to their container at any time
    void indexFilterInContainer()
    {
        QFETCH(QByteArray, container);

        TestModel source({"id"});
        for (int i = 0; i < 4; ++i)
            source.append({i});

        const auto object = create(R"(
            QtObject {
                property QtObject proxy: SortFilterProxyModel {
                    sourceModel: source
                    filters: AllOf { id: allOfFilter }
                    sorters: FilterSorter { id: sorter }
                    proxyRoles: [
                        FilterRole { id: role; name: "filterRole" },
                        SwitchRole { id: switchingRole; name: "switchRole"; defaultValue: "-" }
                    ]
                }
                property QtObject allOf: allOfFilter
                property QtObject filterSorter: sorter
                property QtObject filterRole: role
                property QtObject switchRole: switchingRole
                property QtObject item: IndexFilter { minimumIndex: -1; SwitchRole.value: "last" }
            })", &source);
        QVERIFY(object);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object->property("proxy").value<QObject*>());
        QVERIFY(proxy);
        apply(Append, object->property(container).value<QObject*>(), object->property("item").value<QObject*>());

        const auto check = [&] (const QStringList& ids, const QStringList& idsWithLastFirst) {
            const int count = int(ids.size());
            const int last = count - 1;
            if (container == "allOf")
                QCOMPARE(values(proxy, "id"), QStringList({ids.last()}));
            else
                QCOMPARE(values(proxy, "id"), container == "filterSorter" ? idsWithLastFirst : ids);
            for (int i = 0; container == "filterRole" && i < count; ++i)
                QCOMPARE(proxy->get(i, "filterRole"), QVariant(i == last));
            for (int i = 0; container == "switchRole" && i < count; ++i)
                QCOMPARE(proxy->get(i, "switchRole"), QVariant(i == last ? "last" : "-"));
        };
        check({"0", "1", "2", "3"}, {"3", "0", "1", "2"});

        SignalRecorder recorder(proxy);
        source.append({4});
        check({"0", "1", "2", "3", "4"}, {"4", "0", "1", "2", "3"});
        if (container.endsWith("Role"))
            QCOMPARE(recorder.events.filter("dataChanged").size(), 1);
        source.remove(4);
        check({"0", "1", "2", "3"}, {"3", "0", "1", "2"});
    }

    void indexFilterChangedSource()
    {
        TestModel first({"id"});
        TestModel second({"id"});
        for (int i = 0; i < 3; ++i) {
            first.append({i});
            second.append({10 + i});
        }

        qqsfpm::IndexFilter filter;
        filter.setMaximumIndex(0);
        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&first);
        QCOMPARE(values(&proxy, "id"), QStringList({"0"}));

        proxy.setSourceModel(&second);
        QCOMPARE(values(&proxy, "id"), QStringList({"10"}));
        second.insert(0, {20});
        QCOMPARE(values(&proxy, "id"), QStringList({"20"}));

        QSignalSpy invalidatedSpy(&filter, &qqsfpm::Filter::invalidated);
        first.remove(0);
        QCOMPARE(invalidatedSpy.size(), 0);
    }

    // Only the filter's own connections to the previous source are removed
    void indexFilterChangedSourceKeepsOtherConnections()
    {
        TestModel first({"id"});
        first.append({0});
        TestModel second({"id"});
        second.append({10});

        qqsfpm::IndexFilter filter;
        filter.setMaximumIndex(0);
        int calls = 0;
        connect(&first, &QAbstractItemModel::rowsInserted, &filter, [&calls] { ++calls; });

        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&first);
        QCOMPARE(proxy.rowCount(), 1);
        proxy.setSourceModel(&second);
        QCOMPARE(proxy.rowCount(), 1);

        first.append({1});
        QCOMPARE(calls, 1);
    }

    // Changes of the source that cannot matter do not filter all rows again
    void indexFilterUnaffectedByRowChange()
    {
        TestModel source({"id"});
        for (int i = 0; i < 10; ++i)
            source.append({i});

        qqsfpm::IndexFilter filter;
        filter.setMinimumIndex(1);
        filter.setMaximumIndex(3);
        CountingProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&source);
        QCOMPARE(proxy.rowCount(), 3);

        proxy.calls = 0;
        source.insert(4, {10});
        QCOMPARE(proxy.calls, 1); // only the new row
        source.remove(4);
        QCOMPARE(proxy.calls, 1);
        source.insert(3, {11});
        QVERIFY(proxy.calls > source.rowCount());

        filter.setEnabled(false);
        proxy.calls = 0;
        source.remove(0);
        QCOMPARE(proxy.calls, 0);
    }

    void indexFilterMovedByHandler_data()
    {
        QTest::addColumn<bool>("handlerFirst");
        QTest::newRow("handler before proxy") << true;
        QTest::newRow("handler after proxy") << false;
    }

    // The bounds can be moved by a handler of the same change, to keep a window over the same rows
    void indexFilterMovedByHandler()
    {
        QFETCH(bool, handlerFirst);

        TestModel source({"id"});
        for (int i = 0; i < 8; ++i)
            source.append({i});

        qqsfpm::IndexFilter filter;
        filter.setRange(3, 5);
        const auto move = [&filter] (int offset) {
            filter.setMinimumIndex(filter.minimumIndex().toInt() + offset);
            filter.setMaximumIndex(filter.maximumIndex().toInt() + offset);
        };
        const auto connectHandler = [&] {
            connect(&source, &QAbstractItemModel::rowsInserted, &filter, [move] { move(1); });
            connect(&source, &QAbstractItemModel::rowsRemoved, &filter, [move] { move(-1); });
        };

        if (handlerFirst)
            connectHandler();
        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&source);
        if (!handlerFirst)
            connectHandler();
        const QStringList ids({"3", "4", "5"});
        QCOMPARE(values(&proxy, "id"), ids);

        QAbstractItemModelTester tester(&proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(&proxy);
        source.insert(0, {8});
        QCOMPARE(values(&proxy, "id"), ids);
        source.remove(0);
        QCOMPARE(values(&proxy, "id"), ids);
        QCOMPARE(recorder.events, QStringList());

        // Works at once again after the change
        move(1);
        QCOMPARE(values(&proxy, "id"), QStringList({"4", "5", "6"}));
    }

    // A handler can change the source again before the filter gets to the first change
    void indexFilterNestedRowChange()
    {
        TestModel source({"id"});
        for (int i = 0; i < 4; ++i)
            source.append({i});

        qqsfpm::IndexFilter filter;
        filter.setMaximumIndex(1);
        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&source);
        QCOMPARE(values(&proxy, "id"), QStringList({"0", "1"}));

        bool done = false;
        connect(&source, &QAbstractItemModel::rowsInserted, &proxy, [&] {
            if (!std::exchange(done, true))
                source.append({5});
        });
        source.insert(0, {4});
        QCOMPARE(values(&proxy, "id"), QStringList({"4", "0"}));
    }

    void indexFilterMovedAfterNestedRowChange_data()
    {
        QTest::addColumn<bool>("nestedRemove");
        QTest::addColumn<int>("depth");
        QTest::newRow("insert") << false << 1;
        QTest::newRow("insert twice") << false << 2;
        QTest::newRow("remove") << true << 1;
    }

    // A handler can move the bounds after another one has changed the source again
    void indexFilterMovedAfterNestedRowChange()
    {
        QFETCH(bool, nestedRemove);
        QFETCH(int, depth);

        TestModel source({"id"});
        for (int i = 0; i < 8; ++i)
            source.append({i});

        qqsfpm::IndexFilter filter;
        filter.setRange(3, 5);
        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&source);
        const QStringList ids({"3", "4", "5"});
        QCOMPARE(values(&proxy, "id"), ids);

        // Changes rows after the window, before the bounds are moved
        int nested = 0;
        connect(&source, &QAbstractItemModel::rowsInserted, &proxy, [&] {
            if (nested == depth)
                return;
            ++nested;
            if (nestedRemove)
                source.remove(source.rowCount() - 1);
            else
                source.append({10 + nested});
        });
        connect(&source, &QAbstractItemModel::rowsInserted, &proxy, [&filter] (const QModelIndex&, int first) {
            if (first == 0)
                filter.setRange(4, 6);
        });

        QAbstractItemModelTester tester(&proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        source.insert(0, {8});
        QCOMPARE(nested, depth);
        QCOMPARE(values(&proxy, "id"), ids);

        // The next change is handled as usual
        source.remove(0);
        QCOMPARE(values(&proxy, "id"), QStringList({"4", "5", "6"}));
    }

    // The bounds are moved for the nested change too
    void indexFilterMovedByNestedRowChange()
    {
        TestModel source({"id"});
        for (int i = 0; i < 8; ++i)
            source.append({i});

        qqsfpm::IndexFilter filter;
        filter.setRange(3, 5);
        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&source);
        const QStringList ids({"3", "4", "5"});
        QCOMPARE(values(&proxy, "id"), ids);

        bool nested = false;
        connect(&source, &QAbstractItemModel::rowsInserted, &proxy, [&] {
            if (!std::exchange(nested, true))
                source.insert(0, {9});
        });
        connect(&source, &QAbstractItemModel::rowsInserted, &proxy, [&filter] {
            filter.setRange(filter.minimumIndex().toInt() + 1, filter.maximumIndex().toInt() + 1);
        });

        source.insert(0, {8});
        QVERIFY(nested);
        QCOMPARE(values(&proxy, "id"), ids);
    }

    void indexFilterSetRange()
    {
        TestModel source({"id"});
        for (int i = 0; i < 10; ++i)
            source.append({i});

        const auto object = create(R"(
            CountingProxyModel {
                sourceModel: source
                filters: IndexFilter { id: filter; minimumIndex: 0; maximumIndex: 1 }
                property QtObject filter: filter
                function setRange(minimum, maximum) { filter.setRange(minimum, maximum) }
            })", &source);
        auto* proxy = qobject_cast<CountingProxyModel*>(object.get());
        QVERIFY(proxy);
        auto* filter = qobject_cast<qqsfpm::IndexFilter*>(proxy->property("filter").value<QObject*>());
        QVERIFY(filter);
        QCOMPARE(values(proxy, "id"), QStringList({"0", "1"}));

        QSignalSpy minimumSpy(filter, &qqsfpm::IndexFilter::minimumIndexChanged);
        QSignalSpy maximumSpy(filter, &qqsfpm::IndexFilter::maximumIndexChanged);
        QSignalSpy invalidatedSpy(filter, &qqsfpm::Filter::invalidated);
        SignalRecorder recorder(proxy);
        const auto setRange = [&] (const QVariant& minimum, const QVariant& maximum) {
            invalidatedSpy.clear();
            recorder.events.clear();
            return QMetaObject::invokeMethod(proxy, "setRange", Q_ARG(QVariant, minimum), Q_ARG(QVariant, maximum));
        };

        // Neither the rows between the windows nor all of them are shown on the way
        QVERIFY(setRange(6, 7));
        QCOMPARE(values(proxy, "id"), QStringList({"6", "7"}));
        QCOMPARE(recorder.events, QStringList({"removed 0-1", "inserted 0-1"}));
        QCOMPARE(invalidatedSpy.size(), 1);
        QCOMPARE(minimumSpy.size(), 1);
        QCOMPARE(maximumSpy.size(), 1);

        QVERIFY(setRange(6, 8));
        QCOMPARE(values(proxy, "id"), QStringList({"6", "7", "8"}));
        QCOMPARE(minimumSpy.size(), 1);
        QCOMPARE(maximumSpy.size(), 2);

        QVERIFY(setRange(6, 8));
        QCOMPARE(invalidatedSpy.size(), 0);

        QVERIFY(setRange(-2, QVariant()));
        QCOMPARE(values(proxy, "id"), QStringList({"8", "9"}));
        QCOMPARE(filter->minimumIndex(), QVariant(-2));
        QVERIFY(!filter->maximumIndex().isValid());
    }

    // The getters return references to the values that setRange() changes
    void indexFilterSetRangeFromOwnBounds()
    {
        qqsfpm::IndexFilter filter;
        filter.setRange(3, 5);
        filter.setRange(1, filter.minimumIndex());
        QCOMPARE(filter.minimumIndex(), QVariant(1));
        QCOMPARE(filter.maximumIndex(), QVariant(3));
    }
};

QTEST_GUILESS_MAIN(TestIndexFilter)

#include "tst_indexfilter.moc"
