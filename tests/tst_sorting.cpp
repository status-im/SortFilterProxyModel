#include <QStandardItemModel>

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <utility>

#include "filters/rangefilter.h"
#include "proxyroles/proxyrole.h"
#include "proxytest.h"
#include "qvariantlessthan.h"
#include "sorters/keysorter.h"
#include "sorters/rolesorter.h"
#include "sorters/sorter.h"
#include "sorters/stringsorter.h"

// Its conversion to a string can run code
struct ConvertedValue
{
    int value = 0;
    std::shared_ptr<int> data; // to notice a conversion of a destroyed value
    static inline std::function<void()> onConvert;

    QString toString() const
    {
        if (onConvert)
            onConvert();
        return QString::number(value + *data);
    }
};
Q_DECLARE_METATYPE(ConvertedValue)

// Order of the rows, and the values kept during a sort
class TestSorting : public ProxyTest
{
    Q_OBJECT

private:
    // Rows with an id and a value, in no particular order
    static QList<TestModel::Row> shuffledRows(int count)
    {
        QList<TestModel::Row> rows;
        for (int i = 0; i < count; ++i)
            rows.append({i, (i * 37) % 101});
        return rows;
    }

    // The ids of the rows ordered by value, equal values in the order of the rows
    static QStringList idsByValue(const TestModel& source, int divisor = 1000)
    {
        QList<TestModel::Row> rows = source.rows();
        std::stable_sort(rows.begin(), rows.end(), [divisor] (const TestModel::Row& a, const TestModel::Row& b) {
            return a.at(1).toInt() % divisor < b.at(1).toInt() % divisor;
        });
        QStringList ids;
        for (const TestModel::Row& row : std::as_const(rows))
            ids << row.at(0).toString();
        return ids;
    }

    static void addSorterTypes()
    {
        QTest::addColumn<QByteArray>("sorterType");
        QTest::newRow("RoleSorter") << QByteArray("RoleSorter { roleName: 'v' }");
        QTest::newRow("KeySorter") << QByteArray("KeySorter { key: model.v }");
    }

private Q_SLOTS:
    // The order of the sorters follows every change of the list and of the priorities
    void sorterPriority()
    {
        TestModel source({"id", "a", "b"});
        source.append({0, 1, 2});
        source.append({1, 2, 1});
        source.append({2, 1, 1});
        source.append({3, 2, 2});

        qqsfpm::RoleSorter sorterA;
        sorterA.setRoleName("a");
        qqsfpm::RoleSorter sorterB;
        sorterB.setRoleName("b");

        const QStringList byAThenB({"2", "0", "1", "3"});
        const QStringList byBThenA({"2", "1", "0", "3"});

        QQmlSortFilterProxyModel proxy;
        proxy.setSourceModel(&source);
        proxy.appendSorter(&sorterA);
        proxy.appendSorter(&sorterB);
        QCOMPARE(values(&proxy, "id"), byAThenB);

        sorterB.setPriority(1);
        QCOMPARE(values(&proxy, "id"), byBThenA);

        // Equal priorities: in the order of the list
        sorterA.setPriority(1);
        QCOMPARE(values(&proxy, "id"), byAThenB);

        // A disabled sorter does not invalidate the proxy, but its new priority counts later
        sorterB.setEnabled(false);
        QCOMPARE(values(&proxy, "id"), QStringList({"0", "2", "1", "3"}));
        sorterB.setPriority(2);
        sorterB.setEnabled(true);
        QCOMPARE(values(&proxy, "id"), byBThenA);

        proxy.removeSorter(&sorterB);
        QCOMPARE(values(&proxy, "id"), QStringList({"0", "2", "1", "3"}));

        // Changed while not on the list
        sorterB.setPriority(0);
        proxy.appendSorter(&sorterB);
        QCOMPARE(values(&proxy, "id"), byAThenB);

        proxy.clearSorters();
        QCOMPARE(values(&proxy, "id"), QStringList({"0", "1", "2", "3"}));
    }

    void sortReadsValuesOnce_data()
    {
        QTest::addColumn<QByteArray>("items");
        QTest::addColumn<int>("reads"); // for each row

        QTest::newRow("RoleSorter") << QByteArray("sorters: RoleSorter { roleName: 'v' }") << 1;
        QTest::newRow("StringSorter") << QByteArray("sorters: StringSorter { roleName: 'v' }") << 1;
        QTest::newRow("same role") << QByteArray("sorters: [RoleSorter { roleName: 'v' }, StringSorter { roleName: 'v' }]") << 2;
        QTest::newRow("two roles") << QByteArray("sorters: [RoleSorter { roleName: 'v' }, RoleSorter { roleName: 'id' }]") << 2;
        QTest::newRow("proxy role") << QByteArray(
            "proxyRoles: JoinRole { name: 'joined'; roleNames: ['v'] } sorters: RoleSorter { roleName: 'joined' }") << 1;
        QTest::newRow("unknown role") << QByteArray("sorters: RoleSorter { roleName: 'unknown' }") << 0;
    }

    // Each sorter reads a row at most once during a sort
    void sortReadsValuesOnce()
    {
        QFETCH(QByteArray, items);
        QFETCH(int, reads);

        constexpr int rows = 1000;
        ReadingModel source({"id", "v"});
        source.TestModel::reset(shuffledRows(rows));
        const auto object = create("SortFilterProxyModel {" + items + "}");
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);

        const auto readsOf = [&source] (const std::function<void()>& change) {
            source.reads = 0;
            change();
            return source.reads;
        };
        const int limit = reads * rows;

        const int loadReads = readsOf([&] {
            proxy->setSourceModel(&source);
            proxy->rowCount();
        });
        QVERIFY2(loadReads <= limit, qPrintable(QString::number(loadReads)));

        const int moveReads = readsOf([&] { source.move(0, rows); proxy->rowCount(); });
        QVERIFY2(moveReads <= limit, qPrintable(QString::number(moveReads)));

        auto* sorter = qobject_cast<qqsfpm::Sorter*>(QQmlListReference(proxy, "sorters").at(0));
        QVERIFY(sorter);
        const int sorterReads = readsOf([&] { sorter->setAscendingOrder(false); });
        QVERIFY2(sorterReads <= limit, qPrintable(QString::number(sorterReads)));
    }

    void changeAfterSort_data()
    {
        QTest::addColumn<bool>("filtered");
        QTest::addColumn<bool>("keySorter");
        QTest::addColumn<int>("change");

        const char* changes[] = {"data", "data of many rows", "insert", "remove", "move", "reset", "proxy role",
                                 "sorted role", "another source", "remove and sort"};
        for (int i = 0; i < int(std::size(changes)); ++i) {
            QTest::addRow("%s", changes[i]) << false << false << i;
            QTest::addRow("%s, with filter", changes[i]) << true << false << i;
            QTest::addRow("%s, KeySorter", changes[i]) << false << true << i;
            QTest::addRow("%s, KeySorter with filter", changes[i]) << true << true << i;
        }
    }

    // A change right after a sort, before the event loop runs, must not use the values read before
    void changeAfterSort()
    {
        QFETCH(bool, filtered);
        QFETCH(bool, keySorter);
        QFETCH(int, change);

        TestModel source({"id", "v"});
        source.reset(shuffledRows(100));
        TestModel anotherSource({"id", "v"});
        QList<TestModel::Row> otherRows = shuffledRows(100);
        std::reverse(otherRows.begin(), otherRows.end());
        anotherSource.reset(otherRows);

        const auto object = create(keySorter ? R"(
            SortFilterProxyModel {
                property int divisor: 1000
                property bool byId: false
                sorters: KeySorter { key: byId ? model.id : model.v % divisor }
            })" : R"(
            SortFilterProxyModel {
                property int divisor: 1000
                proxyRoles: ExpressionRole { name: "remainder"; expression: model.v % divisor }
                sorters: RoleSorter { roleName: "remainder" }
            })");
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        qqsfpm::RangeFilter filter;
        filter.setRoleName("v");
        filter.setMinimumValue(0);
        if (filtered)
            proxy->appendFilter(&filter);
        proxy->setSourceModel(&source);
        // Sorts the rows, but unlike rowCount() does not drop the values
        QVERIFY(proxy->mapFromSource(0) >= 0);

        const TestModel* expected = &source;
        int divisor = 1000;
        switch (change) {
        case 0:
            source.set(50, "v", -1 + (filtered ? 1 : 0));
            break;
        case 1:
            for (int i = 0; i < 100; i += 3)
                source.set(i, "v", (i * 53) % 97);
            break;
        case 2:
            source.insert(0, {100, 50});
            break;
        case 3:
            source.remove(0);
            break;
        case 4:
            source.move(0, 60);
            break;
        case 5:
            source.reset(otherRows);
            break;
        case 6:
            divisor = 7;
            proxy->setProperty("divisor", divisor);
            break;
        case 7: {
            if (keySorter) {
                proxy->setProperty("byId", true);
                QVERIFY(proxy->mapFromSource(0) == 0);
                proxy->setProperty("byId", false);
                break;
            }
            QQmlListReference sorters(proxy, "sorters");
            auto* sorter = qobject_cast<qqsfpm::RoleSorter*>(sorters.at(0));
            sorter->setRoleName("id");
            QVERIFY(proxy->mapFromSource(0) == 0);
            sorter->setRoleName("remainder");
            break;
        }
        case 8:
            proxy->setSourceModel(&anotherSource);
            expected = &anotherSource;
            break;
        case 9:
            source.remove(0);
            proxy->sort(0, Qt::DescendingOrder);
            proxy->sort(0, Qt::AscendingOrder);
            break;
        }
        QCOMPARE(values(proxy, "id"), idsByValue(*expected, divisor));
    }

    // Code connected to the source before the proxy runs before the proxy knows about the change
    void sorterChangedBySourceHandler()
    {
        TestModel source({"id", "v"});
        source.reset(shuffledRows(100));
        qqsfpm::RoleSorter sorter;
        sorter.setRoleName("v");
        QQmlSortFilterProxyModel proxy;

        QStringList ids;
        connect(&source, &QAbstractItemModel::dataChanged, &proxy, [&] {
            sorter.setAscendingOrder(true);
            ids = values(&proxy, "id");
        });
        sorter.setAscendingOrder(false);
        proxy.appendSorter(&sorter);
        proxy.setSourceModel(&source);
        proxy.mapFromSource(0);

        source.set(50, "v", -1);
        QCOMPARE(ids, idsByValue(source));
        QCOMPARE(values(&proxy, "id"), idsByValue(source));
    }

    // Each proxy keeps its own values
    void sorterOfTwoProxies_data() { addSorterTypes(); }

    void sorterOfTwoProxies()
    {
        QFETCH(QByteArray, sorterType);

        TestModel source({"id", "v"});
        source.reset(shuffledRows(100));
        TestModel anotherSource({"id", "v"});
        QList<TestModel::Row> otherRows = shuffledRows(100);
        std::reverse(otherRows.begin(), otherRows.end());
        anotherSource.reset(otherRows);

        const auto object = create(sorterType);
        auto* sorter = qobject_cast<qqsfpm::Sorter*>(object.get());
        QVERIFY(sorter);
        QQmlSortFilterProxyModel proxy;
        proxy.appendSorter(sorter);
        proxy.setSourceModel(&source);
        QQmlSortFilterProxyModel anotherProxy;
        anotherProxy.appendSorter(sorter);
        anotherProxy.setSourceModel(&anotherSource);

        proxy.mapFromSource(0);
        anotherProxy.mapFromSource(0);
        QCOMPARE(values(&proxy, "id"), idsByValue(source));
        QCOMPARE(values(&anotherProxy, "id"), idsByValue(anotherSource));
    }

    // Reading can run code that uses the proxy, which drops the values between two reads
    void proxyUsedByReading_data() { addSorterTypes(); }

    void proxyUsedByReading()
    {
        QFETCH(QByteArray, sorterType);

        ReadingModel source({"id", "v"});
        source.TestModel::reset(shuffledRows(200));
        const auto object = create(sorterType);
        auto* sorter = qobject_cast<qqsfpm::Sorter*>(object.get());
        QVERIFY(sorter);
        QQmlSortFilterProxyModel proxy;
        proxy.appendSorter(sorter);
        proxy.setSourceModel(&source);
        proxy.rowCount();

        int reads = 0;
        source.onRead = [&] {
            // Rare enough that some values are found in between
            if (++reads % 111 == 0)
                proxy.rowCount();
        };
        sorter->setAscendingOrder(false);
        sorter->setAscendingOrder(true);
        source.onRead = nullptr;
        QVERIFY(reads > 200);
        QCOMPARE(values(&proxy, "id"), idsByValue(source));
    }

    void sortAgain_data()
    {
        QTest::addColumn<bool>("signalled");
        QTest::newRow("change with dataChanged") << true;
        QTest::newRow("change without a signal") << false;
    }

    // sort() of a proxy that does not sort by itself uses the current values
    void sortAgain()
    {
        QFETCH(bool, signalled);

        ReadingModel source({"id", "v"});
        source.TestModel::reset(shuffledRows(100));
        qqsfpm::RoleSorter sorter;
        sorter.setRoleName("v");
        QQmlSortFilterProxyModel proxy;
        proxy.setDynamicSortFilter(false);
        proxy.appendSorter(&sorter);
        proxy.setSourceModel(&source);
        proxy.sort(0);
        QVERIFY(proxy.mapFromSource(0) >= 0);

        {
            const QSignalBlocker blocker(signalled ? nullptr : &source);
            source.set(50, "v", -1);
        }
        proxy.sort(0);
        QCOMPARE(values(&proxy, "id"), idsByValue(source));
    }

    // The values are kept only for the first column
    void sortBySecondColumn_data() { addSorterTypes(); }

    void sortBySecondColumn()
    {
        QFETCH(QByteArray, sorterType);

        QStandardItemModel source;
        source.setItemRoleNames({{Qt::DisplayRole, "v"}});
        constexpr int rows = 100;
        for (int i = 0; i < rows; ++i) {
            QList<QStandardItem*> items{new QStandardItem, new QStandardItem};
            items[0]->setData((i * 37) % 101, Qt::DisplayRole);
            items[1]->setData((i * 53) % 103, Qt::DisplayRole);
            source.appendRow(items);
        }
        const auto object = create(sorterType);
        auto* sorter = qobject_cast<qqsfpm::Sorter*>(object.get());
        QVERIFY(sorter);
        QQmlSortFilterProxyModel proxy;
        proxy.appendSorter(sorter);
        proxy.setSourceModel(&source);

        const auto isSorted = [&proxy] (int column) {
            for (int i = 1; i < rows; ++i) {
                if (proxy.index(i - 1, column).data().toInt() > proxy.index(i, column).data().toInt())
                    return false;
            }
            return proxy.rowCount() == rows;
        };
        QVERIFY(proxy.mapFromSource(0) >= 0);
        proxy.sort(1);
        QVERIFY(isSorted(1));
        proxy.sort(0);
        QVERIFY(isSorted(0));
    }

    // The role name changes at once, also in a delayed proxy that sorts by the new role later
    void roleNameChangedByReading()
    {
        ReadingModel source({"id", "v"});
        source.TestModel::reset(shuffledRows(100));
        qqsfpm::RoleSorter sorter;
        sorter.setRoleName("v");
        QQmlSortFilterProxyModel proxy;
        proxy.appendSorter(&sorter);
        proxy.setSourceModel(&source);
        proxy.rowCount();
        proxy.setDelayed(true);

        int reads = 0;
        source.onRead = [&] {
            if (++reads == 50)
                sorter.setRoleName("id");
        };
        sorter.setAscendingOrder(false);
        QCoreApplication::processEvents();
        source.onRead = nullptr;
        QCOMPARE(sorter.roleName(), "id");

        QCoreApplication::processEvents();
        QStringList ids;
        for (int i = 99; i >= 0; --i)
            ids << QString::number(i);
        QCOMPARE(values(&proxy, "id"), ids);
    }

    // The conversion of a compared value can use the proxy too, which drops the value
    void proxyUsedByConversion()
    {
        QVERIFY(QMetaType::registerConverter(&ConvertedValue::toString));
        const auto data = std::make_shared<int>(1000);
        QList<TestModel::Row> rows = shuffledRows(100);
        for (TestModel::Row& row : rows)
            row[1] = QVariant::fromValue(ConvertedValue{row.at(1).toInt(), data});

        // Returns values that nothing else refers to
        class ValueRole : public qqsfpm::ProxyRole
        {
        public:
            QStringList names() override { return {"converted"}; }
        private:
            QVariant data(const QModelIndex& index, const QQmlSortFilterProxyModel& proxy, const QString&) override
            {
                const auto value = proxy.sourceData(index, QStringLiteral("v")).value<ConvertedValue>();
                return QVariant::fromValue(ConvertedValue{value.value, std::make_shared<int>(*value.data)});
            }
        } role;

        TestModel source({"id", "v"});
        source.reset(rows);
        qqsfpm::StringSorter sorter;
        sorter.setRoleName("converted");
        QQmlSortFilterProxyModel proxy;
        proxy.appendProxyRole(&role);
        proxy.appendSorter(&sorter);
        proxy.setSourceModel(&source);
        proxy.rowCount();

        int conversions = 0;
        ConvertedValue::onConvert = [&] {
            if (++conversions % 31 == 0)
                proxy.rowCount();
        };
        sorter.setAscendingOrder(false);
        sorter.setAscendingOrder(true);
        ConvertedValue::onConvert = nullptr;
        QVERIFY(conversions > 31);

        TestModel numbers({"id", "v"});
        numbers.reset(shuffledRows(100));
        QCOMPARE(values(&proxy, "id"), idsByValue(numbers));
    }

    // The rows of a tree are only unique together with their parent
    void sortedTree_data() { addSorterTypes(); }

    void sortedTree()
    {
        QFETCH(QByteArray, sorterType);

        QStandardItemModel source;
        source.setItemRoleNames({{Qt::DisplayRole, "v"}});
        constexpr int rows = 100;
        for (int i = 0; i < rows; ++i) {
            auto* item = new QStandardItem;
            item->setData((i * 37) % 101, Qt::DisplayRole);
            source.appendRow(item);
        }
        for (int i = 0; i < rows; ++i) {
            auto* item = new QStandardItem;
            item->setData((i * 53) % 103, Qt::DisplayRole);
            source.item(0)->appendRow(item);
        }

        const auto object = create(sorterType);
        auto* sorter = qobject_cast<qqsfpm::Sorter*>(object.get());
        QVERIFY(sorter);
        QQmlSortFilterProxyModel proxy;
        proxy.appendSorter(sorter);
        proxy.setSourceModel(&source);

        const auto isSorted = [&] (const QModelIndex& parent) {
            if (proxy.rowCount(parent) != rows)
                return false;
            for (int i = 1; i < rows; ++i) {
                const int previous = proxy.index(i - 1, 0, parent).data().toInt();
                const int current = proxy.index(i, 0, parent).data().toInt();
                if (sorter->ascendingOrder() ? previous > current : previous < current)
                    return false;
            }
            return true;
        };
        // Sorts the first level, then the second one, without rowCount() in between
        const QModelIndex parent = proxy.mapFromSource(source.index(0, 0));
        QVERIFY(proxy.mapFromSource(source.index(0, 0, source.index(0, 0))).isValid());
        QVERIFY(isSorted(parent));
        QVERIFY(isSorted({}));

        // Sorts both levels at once
        sorter->setAscendingOrder(false);
        QVERIFY(isSorted(proxy.mapFromSource(source.index(0, 0))));
        QVERIFY(isSorted({}));
    }

    void sortValuesReleased_data()
    {
        QTest::addColumn<int>("release");
        QTest::newRow("rowCount") << 0;
        QTest::newRow("event loop") << 1;
        QTest::newRow("sorter change") << 2;
    }

    // The memory is only needed while the rows are sorted
    void sortValuesReleased()
    {
        QFETCH(int, release);

        const auto shared = std::make_shared<int>(0);
        QList<TestModel::Row> rows;
        for (int i = 0; i < 100; ++i)
            rows.append({i, i});
        ReadingModel source({"id", "v"});
        source.TestModel::reset(rows);

        // A proxy role that returns a new reference each time
        class SharedRole : public qqsfpm::ProxyRole
        {
        public:
            std::shared_ptr<int> shared;
            QStringList names() override { return {"shared"}; }
        private:
            QVariant data(const QModelIndex&, const QQmlSortFilterProxyModel&, const QString&) override
            {
                return QVariant::fromValue(shared);
            }
        } role;
        role.shared = shared;

        qqsfpm::RoleSorter sorter;
        sorter.setRoleName("shared");
        QQmlSortFilterProxyModel proxy;
        proxy.appendProxyRole(&role);
        proxy.appendSorter(&sorter);
        const long references = shared.use_count();

        proxy.setSourceModel(&source);
        proxy.mapFromSource(0);
        QVERIFY(shared.use_count() > references);
        if (release == 0)
            proxy.rowCount();
        else if (release == 1)
            QCoreApplication::processEvents();
        else
            sorter.setAscendingOrder(false);
        QCOMPARE(shared.use_count(), references);
    }

    void keySorterOrder_data()
    {
        QTest::addColumn<QByteArray>("key");
        QTest::addColumn<QVariantList>("sorted"); // values in ascending order

        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double infinity = std::numeric_limits<double>::infinity();
        const QByteArray v = "model.v";
        const QUrl urlA("http://a.example"), urlB("http://b.example");

        QTest::newRow("integers") << v << QVariantList{std::numeric_limits<int>::min(), -5, 0, 3, 20, std::numeric_limits<int>::max()};
        QTest::newRow("integers and fractions") << v << QVariantList{-1.5, -1, 0.5, 1, 1.5, 2};
        QTest::newRow("large numbers") << v << QVariantList{-infinity, -5000000000LL, 1.5, 5000000000LL, 5000000001LL, 1e300, infinity};
        QTest::newRow("unsigned") << v << QVariantList{0u, 5u, 4000000000u, 5000000000ull};
        QTest::newRow("bools") << v << QVariantList{false, true};
        QTest::newRow("strings") << v << QVariantList{"", "10", "9", "B", "a", "b", "ą"};
        QTest::newRow("strings without case") << QByteArray("model.v.toLowerCase()") << QVariantList{"a", "B", "c", "D"};
        QTest::newRow("dates") << v << QVariantList{QDateTime(QDate(1950, 1, 1), QTime(0, 0)), QDateTime(QDate(2020, 1, 1), QTime(0, 0)),
                                                    QDateTime(QDate(2020, 1, 1), QTime(0, 0, 0, 1)), QDateTime(QDate(2026, 1, 1), QTime(0, 0))};
        QTest::newRow("times of dates") << QByteArray("model.v.getTime()")
                                        << QVariantList{QDateTime(QDate(1950, 1, 1), QTime(0, 0)), QDateTime(QDate(2020, 1, 1), QTime(0, 0))};
        QTest::newRow("urls") << v << QVariantList{urlA, urlB};
        QTest::newRow("missing") << v << QVariantList{1, 2, QVariant(), QVariant::fromValue(nullptr), nan, QDateTime()};
        QTest::newRow("types") << v << QVariantList{-1, true, 2, "0", "a", QVariant()};
        QTest::newRow("computed") << QByteArray("-v") << QVariantList{9, 5, 1};
        QTest::newRow("name without model") << QByteArray("v") << QVariantList{1, 5, 9};
        QTest::newRow("block") << QByteArray("{ const x = model.v; return x * x }") << QVariantList{0, -1, 2, -3};
        QTest::newRow("index") << QByteArray("-model.index * 0 + v") << QVariantList{1, 2, 3};
        QTest::newRow("equal") << QByteArray("5") << QVariantList{3, 1, 2};
    }

    void keySorterOrder()
    {
        QFETCH(QByteArray, key);
        QFETCH(QVariantList, sorted);
        const bool equal = key == "5";
        const bool missing = QTest::currentDataTag() == QByteArray("missing");

        // Every rotation of the rows, and the reversed ones
        for (int i = 0; i < 2 * sorted.size(); ++i) {
            TestModel source({"id", "v"});
            QList<TestModel::Row> rows;
            for (int id = 0; id < sorted.size(); ++id)
                rows.append({id, sorted.at(id)});
            if (i >= sorted.size())
                std::reverse(rows.begin(), rows.end());
            std::rotate(rows.begin(), rows.begin() + i % sorted.size(), rows.end());
            source.reset(rows);

            // Rows with equal keys, or without one, stay in the order of the source
            QStringList expected, expectedDescending;
            QStringList sourceIds = values(&source, "id");
            for (int id = 0; id < sorted.size(); ++id)
                expected << QString::number(id);
            expectedDescending = QStringList(expected.crbegin(), expected.crend());
            if (equal)
                expected = expectedDescending = sourceIds;
            if (missing) {
                sourceIds.removeAll("0");
                sourceIds.removeAll("1");
                expected = QStringList{"0", "1"} + sourceIds;
                expectedDescending = sourceIds + QStringList{"1", "0"};
            }

            const auto object = create("SortFilterProxyModel { sourceModel: source; sorters: KeySorter { key: " + key + "\n} }", &source);
            auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
            QVERIFY(proxy);
            QCOMPARE(values(proxy, "id"), expected);
            qobject_cast<qqsfpm::Sorter*>(QQmlListReference(proxy, "sorters").at(0))->setAscendingOrder(false);
            QCOMPARE(values(proxy, "id"), expectedDescending);
        }
    }

    // Rows without a usable key are last
    void keySorterWarnings_data()
    {
        QTest::addColumn<QByteArray>("key");
        QTest::addColumn<QString>("warning");
        QTest::newRow("error") << QByteArray("model.v === 1 ? undefinedName : model.v") << "ReferenceError: undefinedName is not defined";
        QTest::newRow("array") << QByteArray("model.v === 1 ? [1] : model.v") << "Can't convert result to a number or a string";
        QTest::newRow("object") << QByteArray("model.v === 1 ? ({x: 1}) : model.v") << "Can't convert result to a number or a string";
    }

    void keySorterWarnings()
    {
        QFETCH(QByteArray, key);
        QFETCH(QString, warning);

        TestModel source({"v"});
        source.reset({{1}, {3}, {2}});
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QRegularExpression::escape(warning)));
        const auto object = create("SortFilterProxyModel { sourceModel: source; sorters: KeySorter { key: " + key + " } }", &source);
        QVERIFY(object);
        QCOMPARE(values(qobject_cast<QQmlSortFilterProxyModel*>(object.get()), "v"), QStringList({"2", "3", "1"}));
    }

    void keySorterEvaluations_data()
    {
        QTest::addColumn<int>("rows");
        QTest::newRow("1 row") << 1;
        QTest::newRow("few rows") << 100;
        QTest::newRow("many rows") << 5000;
    }

    // The expression is evaluated once for each compared row
    void keySorterEvaluations()
    {
        QFETCH(int, rows);

        ReadingModel source({"id", "v"});
        source.TestModel::reset(shuffledRows(rows));
        const auto object = create(R"(
            SortFilterProxyModel {
                sorters: KeySorter { key: model.v }
            })");
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        const auto readsOf = [&source] (const std::function<void()>& change) {
            source.reads = 0;
            change();
            return source.reads;
        };
        const int all = rows > 1 ? rows : 0;

        QCOMPARE(readsOf([&] { proxy->setSourceModel(&source); proxy->rowCount(); }), all);
        QCOMPARE(readsOf([&] { proxy->rowCount(); }), 0);
        // The keys are read again for each sort
        auto* sorter = qobject_cast<qqsfpm::Sorter*>(QQmlListReference(proxy, "sorters").at(0));
        QCOMPARE(readsOf([&] { sorter->setAscendingOrder(false); proxy->rowCount(); }), all);
        QCOMPARE(readsOf([&] { sorter->setAscendingOrder(true); proxy->rowCount(); }), all);

        // The place of a new row is found with a binary search
        int most = 1;
        for (int n = rows; n > 0; n /= 2)
            ++most;
        for (int v : {-1, 50, 1000}) {
            const int reads = readsOf([&] { source.insert(rows / 2, {rows, v}); proxy->rowCount(); });
            QVERIFY2(reads <= most, qPrintable(QStringLiteral("%1 reads, at most %2").arg(reads).arg(most)));
            source.remove(rows / 2);
        }
        QCOMPARE(values(proxy, "id"), idsByValue(source));
    }

    void keySorterChanges()
    {
        TestModel source({"id", "v", "name"});
        source.reset({{0, 2, "b"}, {1, 1, "c"}, {2, 3, "a"}});
        const auto object = create(R"(
            SortFilterProxyModel {
                property bool byName: false
                property alias firstEnabled: first.enabled
                sourceModel: source
                sorters: [
                    KeySorter { id: first; key: byName ? model.name : model.v },
                    KeySorter { key: -model.id }
                ]
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        QCOMPARE(values(proxy, "id"), QStringList({"1", "0", "2"}));
        proxy->setProperty("byName", true);
        QCOMPARE(values(proxy, "id"), QStringList({"2", "0", "1"}));
        source.set(0, "name", "d");
        QCOMPARE(values(proxy, "id"), QStringList({"2", "1", "0"}));
        source.set(2, "name", "d"); // equal, the second sorter decides
        QCOMPARE(values(proxy, "id"), QStringList({"1", "2", "0"}));
        source.append({3, 0, "0"});
        QCOMPARE(values(proxy, "id"), QStringList({"3", "1", "2", "0"}));
        proxy->setProperty("byName", false);
        QCOMPARE(values(proxy, "id"), QStringList({"3", "1", "0", "2"}));
        proxy->setProperty("firstEnabled", false);
        QCOMPARE(values(proxy, "id"), QStringList({"3", "2", "1", "0"}));
        proxy->setProperty("byName", true); // of the disabled sorter
        QCOMPARE(values(proxy, "id"), QStringList({"3", "2", "1", "0"}));
        proxy->setProperty("firstEnabled", true);
        QCOMPARE(values(proxy, "id"), QStringList({"3", "1", "2", "0"}));
    }

    // Roles with the names of the properties of the sorter
    void keySorterRoleNames_data()
    {
        QTest::addColumn<QByteArray>("name");
        for (const char* name : {"key", "enabled", "priority", "sortOrder", "objectName", "model", "constructor"})
            QTest::newRow(name) << QByteArray(name);
    }

    void keySorterRoleNames()
    {
        QFETCH(QByteArray, name);
        TestModel source({"id", name});
        source.reset({{0, 2}, {1, 3}, {2, 1}});
        for (const QByteArray& key : {name, "model." + name}) {
            if (key == "model")
                continue; // the object with all roles
            const auto object = create("SortFilterProxyModel { sourceModel: source; sorters: KeySorter { key: " + key + " } }", &source);
            QVERIFY(object);
            QCOMPARE(values(qobject_cast<QQmlSortFilterProxyModel*>(object.get()), "id"), QStringList({"2", "0", "1"}));
        }
    }

    // Without an expression, or created without a QML context, it keeps the order of the source
    void keySorterWithoutKey()
    {
        TestModel source({"id", "v"});
        source.reset({{0, 2}, {1, 1}});
        const auto object = create("SortFilterProxyModel { sourceModel: source; sorters: KeySorter {} }", &source);
        QVERIFY(object);
        QCOMPARE(values(qobject_cast<QQmlSortFilterProxyModel*>(object.get()), "id"), QStringList({"0", "1"}));

        qqsfpm::KeySorter sorter;
        QQmlSortFilterProxyModel proxy;
        proxy.appendSorter(&sorter);
        proxy.setSourceModel(&source);
        QCOMPARE(values(&proxy, "id"), QStringList({"0", "1"}));
    }

    // The key of a row can depend on a proxy that uses the same sorter
    void keySorterUsedByItsKey()
    {
        TestModel source({"id", "v"});
        source.reset(shuffledRows(300));
        TestModel otherSource({"id", "v"});
        otherSource.reset({{0, 7}, {1, 5}, {2, 6}});
        const auto object = create(R"(
            QtObject {
                id: root
                property QtObject other
                property QtObject sorter: KeySorter {
                    key: {
                        if (root.other && model.index % 50 === 0)
                            root.other.ascendingSortOrder = !root.other.ascendingSortOrder
                        return model.v
                    }
                }
            })");
        QVERIFY(object);
        auto* sorter = qobject_cast<qqsfpm::Sorter*>(object->property("sorter").value<QObject*>());
        QVERIFY(sorter);
        QQmlSortFilterProxyModel other, proxy;
        for (auto* model : {&other, &proxy})
            model->appendSorter(sorter);
        other.setSourceModel(&otherSource);
        proxy.setSourceModel(&source);
        // The other proxy sorts while the keys of this one are read
        connect(&other, &QQmlSortFilterProxyModel::ascendingSortOrderChanged, &other, [&] { other.invalidate(); proxy.rowCount(); });
        object->setProperty("other", QVariant::fromValue<QObject*>(&other));
        QCOMPARE(values(&proxy, "id"), idsByValue(source));
        object->setProperty("other", QVariant::fromValue<QObject*>(nullptr));
        QCOMPARE(values(&other, "id"), QStringList({"1", "2", "0"}));
        proxy.clearSorters();
        other.clearSorters();
    }

    // The shortcuts for common number types give the same result as QVariant::compare
    void variantLessThan()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double infinity = std::numeric_limits<double>::infinity();
        const QVariantList variants = {
            {}, 0, -1, 1, 2, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(),
            0LL, -1LL, 3LL, std::numeric_limits<qlonglong>::min(), std::numeric_limits<qlonglong>::max(),
            0., -0., 1.5, -1.5, nan, infinity, -infinity, 2u, true, "1", "a", QDate(2026, 1, 1)
        };
        for (const QVariant& left : variants) {
            for (const QVariant& right : variants) {
                QVERIFY2(qqsfpm::lessThan(left, right) == (QVariant::compare(left, right) == QPartialOrdering::Less),
                         qPrintable(QStringLiteral("%1 %2, %3 %4").arg(left.typeName(), left.toString(),
                                                                       right.typeName(), right.toString())));
            }
        }
    }
};

QTEST_GUILESS_MAIN(TestSorting)

#include "tst_sorting.moc"
