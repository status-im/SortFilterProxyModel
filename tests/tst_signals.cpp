#include <QAbstractItemModelTester>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QRandomGenerator>
#include <QStandardItemModel>
#include <QtTest>

#include <algorithm>
#include <functional>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include "filters/expressionfilter.h"
#include "filters/filter.h"
#include "filters/indexfilter.h"
#include "filters/rangefilter.h"
#include "proxyroles/expressionrole.h"
#include "proxyroles/joinrole.h"
#include "proxyroles/proxyrole.h"
#include "qqmlsortfilterproxymodel.h"
#include "qvariantlessthan.h"
#include "signalrecorder.h"
#include "sorters/expressionsorter.h"
#include "sorters/keysorter.h"
#include "sorters/rolesorter.h"
#include "sorters/sorter.h"
#include "sorters/stringsorter.h"
#include "testmodel.h"

using qqsfpm::QQmlSortFilterProxyModel;

// Counts how many times rows are filtered and compared
class CountingProxyModel : public QQmlSortFilterProxyModel
{
    Q_OBJECT

public:
    mutable int calls = 0;

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override
    {
        ++calls;
        return QQmlSortFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
    }

    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override
    {
        ++calls;
        return QQmlSortFilterProxyModel::lessThan(left, right);
    }
};

// Counts how many times the data is read and can run code while it is read
class ReadingModel : public TestModel
{
    Q_OBJECT

public:
    using TestModel::TestModel;

    QVariant data(const QModelIndex& index, int role) const override
    {
        const QVariant value = TestModel::data(index, role);
        ++reads;
        if (onRead)
            onRead();
        return value;
    }

    mutable int reads = 0;
    std::function<void()> onRead;
};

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
        component.setData("import QtQml\nimport QtQml.Models\nimport SortFilterProxyModel\nimport SortFilterProxyModelTests\n" + qml,
                          QUrl(QStringLiteral("test.qml"))); // an expression with "return" needs a URL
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
    void initTestCase()
    {
        qmlRegisterType<CountingProxyModel>("SortFilterProxyModelTests", 1, 0, "CountingProxyModel");
    }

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

    void sorterChange_data()
    {
        QTest::addColumn<bool>("delayed");
        QTest::addColumn<bool>("dynamic");
        QTest::newRow("immediate") << false << true;
        QTest::newRow("delayed") << true << true;
        QTest::newRow("not dynamic") << false << false;
    }

    // A sorter change only moves rows, so that views can keep their delegates
    void sorterChange()
    {
        QFETCH(bool, delayed);
        QFETCH(bool, dynamic);

        TestModel source({"v", "w"});
        source.append({1, 2});
        source.append({2, 1});
        source.append({3, 3});

        qqsfpm::RangeFilter filter;
        filter.setRoleName("v");
        filter.setMaximumValue(2);
        qqsfpm::RoleSorter sorter;
        sorter.setRoleName("v");
        qqsfpm::RoleSorter otherSorter;
        otherSorter.setRoleName("w");

        QQmlSortFilterProxyModel proxy;
        proxy.setDynamicSortFilter(dynamic);
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&source);
        proxy.setDelayed(delayed);
        QCOMPARE(values(&proxy, "v"), QStringList({"1", "2"}));

        QAbstractItemModelTester tester(&proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(&proxy);
        const QPersistentModelIndex persistent = proxy.index(0, 0);

        const auto check = [&] (const char* change, const QStringList& expected) {
            QCoreApplication::processEvents();
            QVERIFY2(values(&proxy, "v") == expected, change);
            QVERIFY2(recorder.events == QStringList({"layoutChanged sort"}), qPrintable(change + (": " + recorder.events.join(", "))));
            QCOMPARE(recorder.rowCountChangesInLayoutChanged, 0);
            QCOMPARE(persistent.data(proxy.roleForName("v")), QVariant(1));
            recorder.events.clear();
        };

        sorter.setAscendingOrder(false);
        proxy.appendSorter(&sorter);
        check("append", {"2", "1"});
        sorter.setAscendingOrder(true);
        check("order", {"1", "2"});
        proxy.appendSorter(&otherSorter);
        check("append second", {"1", "2"});
        otherSorter.setPriority(1);
        check("priority", {"2", "1"});
        otherSorter.setEnabled(false);
        check("disable", {"1", "2"});
        otherSorter.setEnabled(true);
        check("enable", {"2", "1"});
        proxy.removeSorter(&otherSorter);
        check("remove", {"1", "2"});
        sorter.setRoleName("w");
        check("role", {"2", "1"});
        proxy.clearSorters();
        check("clear", {"1", "2"});

        QCOMPARE(proxy.dynamicSortFilter(), dynamic);
    }

    // Sorting in place uses the setter of the property, which removes a binding
    void sorterChangeKeepsDynamicSortFilterBinding()
    {
        TestModel source({"v"});
        source.append({1});
        source.append({2});

        const auto object = create(R"(
            CountingProxyModel {
                property bool dynamic: true
                sourceModel: source
                dynamicSortFilter: dynamic
                sorters: RoleSorter { id: sorter; roleName: "v" }
                property QtObject sorter: sorter
            })", &source);
        auto* proxy = qobject_cast<CountingProxyModel*>(object.get());
        QVERIFY(proxy);
        auto* sorter = qobject_cast<qqsfpm::Sorter*>(proxy->property("sorter").value<QObject*>());
        QVERIFY(sorter);
        QCOMPARE(values(proxy, "v"), QStringList({"1", "2"}));

        SignalRecorder recorder(proxy);
        sorter->setAscendingOrder(false);
        QCOMPARE(values(proxy, "v"), QStringList({"2", "1"}));
        QCOMPARE(recorder.events, QStringList({"layoutChanged sort"}));

        proxy->setProperty("dynamic", false);
        QCOMPARE(proxy->dynamicSortFilter(), false);
        sorter->setAscendingOrder(true);
        QCOMPARE(values(proxy, "v"), QStringList({"1", "2"}));
        proxy->setProperty("dynamic", true);
        QCOMPARE(proxy->dynamicSortFilter(), true);
    }

    // Both kinds of changes in one batch
    void delayedFilterAndSorterChange()
    {
        TestModel source({"v"});
        for (int i = 0; i < 5; ++i)
            source.append({i});

        const auto object = create(R"(
            SortFilterProxyModel {
                property int minimum: 0
                property bool ascending: true
                sourceModel: source
                delayed: true
                filters: RangeFilter { roleName: "v"; minimumValue: minimum }
                sorters: RoleSorter { roleName: "v"; ascendingOrder: ascending }
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        QCOMPARE(proxy->rowCount(), 5);

        QAbstractItemModelTester tester(proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(proxy);

        proxy->setProperty("minimum", 2);
        proxy->setProperty("ascending", false);
        QCOMPARE(recorder.events, QStringList());
        QCoreApplication::processEvents();
        QCOMPARE(values(proxy, "v"), QStringList({"4", "3", "2"}));
        QCOMPARE(recorder.events, QStringList({"removed 0-1", "layoutChanged sort"}));

        recorder.events.clear();
        proxy->setProperty("ascending", true);
        proxy->setProperty("minimum", 1);
        QCoreApplication::processEvents();
        QCOMPARE(values(proxy, "v"), QStringList({"1", "2", "3", "4"}));
        QCOMPARE(recorder.events.size(), 2);
        QCOMPARE(recorder.events.filter("inserted").size(), 1);
        QCOMPARE(recorder.events.filter("layoutChanged sort").size(), 1);
        QCOMPARE(recorder.rowCountChangesInLayoutChanged, 0);
    }

    void proxyRoleChange_data() { filterChange_data(); }

    // Rows can be filtered and sorted by a proxy role
    void proxyRoleChange()
    {
        QFETCH(bool, delayed);

        TestModel source({"v"});
        for (int i = 0; i < 5; ++i)
            source.append({i});

        const auto object = create(R"(
            SortFilterProxyModel {
                id: root
                property int threshold: 0
                sourceModel: source
                proxyRoles: ExpressionRole { name: "accepted"; expression: model.v >= root.threshold }
                filters: ValueFilter { roleName: "accepted"; value: true }
                sorters: RoleSorter { roleName: "v" }
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        proxy->setDelayed(delayed);
        QCOMPARE(proxy->rowCount(), 5);

        QAbstractItemModelTester tester(proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(proxy);

        proxy->setProperty("threshold", 3);
        QCoreApplication::processEvents();
        QCOMPARE(values(proxy, "v"), QStringList({"3", "4"}));
        QCOMPARE(recorder.events, QStringList({"removed 0-2", "layoutChanged sort", "dataChanged 0-1"}));

        recorder.events.clear();
        proxy->setProperty("threshold", 2);
        QCoreApplication::processEvents();
        QCOMPARE(values(proxy, "v"), QStringList({"2", "3", "4"}));
        QCOMPARE(recorder.events, QStringList({"inserted 0-0", "layoutChanged sort", "dataChanged 0-2"}));
        QCOMPARE(recorder.rowCountChangesInLayoutChanged, 0);
    }

    // A proxy without sorters does not emit layoutChanged, so a proxy using it as a source removes
    // the rows with rowsRemoved
    void proxyRoleChangeInSourceProxy()
    {
        TestModel source({"v"});
        for (int i = 0; i < 5; ++i)
            source.append({i});

        const auto object = create(R"(
            SortFilterProxyModel {
                id: root
                property int threshold: 0
                sourceModel: SortFilterProxyModel {
                    sourceModel: source
                    proxyRoles: ExpressionRole { name: "accepted"; expression: model.v >= root.threshold }
                }
                filters: ValueFilter { roleName: "accepted"; value: true }
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        QCOMPARE(proxy->rowCount(), 5);

        QAbstractItemModelTester tester(proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(proxy);
        proxy->setProperty("threshold", 3);
        QCOMPARE(values(proxy, "v"), QStringList({"3", "4"}));
        QCOMPARE(recorder.events, QStringList({"removed 0-2", "dataChanged 0-1"}));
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

    void noSourceModel()
    {
        const auto object = create("SortFilterProxyModel { proxyRoles: JoinRole { name: \"joined\" } }");
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);

        QCOMPARE(proxy->roleNames().size(), 0);
        QCOMPARE(proxy->get(0), QVariantMap());
        QCOMPARE(proxy->get(0, "v"), QVariant());
    }

    void sourceModelGone_data()
    {
        QTest::addColumn<bool>("destroyed");
        QTest::newRow("set to null") << false;
        QTest::newRow("destroyed") << true;
    }

    void sourceModelGone()
    {
        QFETCH(bool, destroyed);

        auto source = std::make_unique<TestModel>(QStringList{"v"});
        source->append({1});

        const auto object = create(R"(
            SortFilterProxyModel {
                proxyRoles: JoinRole { name: "joined"; roleNames: ["v"] }
                sorters: RoleSorter { roleName: "v" }
            })");
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        proxy->setSourceModel(source.get());
        QCOMPARE(proxy->get(0), QVariantMap({{"v", 1}, {"joined", "1"}}));
        const int role = proxy->roleForName("v");
        const int proxyRole = proxy->roleForName("joined");

        if (destroyed)
            source.reset();
        else
            proxy->setSourceModel(nullptr);

        QCOMPARE(proxy->rowCount(), 0);
        QCOMPARE(proxy->roleNames().size(), 0);
        QCOMPARE(proxy->roleForName("v"), -1);
        QCOMPARE(proxy->get(0), QVariantMap());
        QCOMPARE(proxy->data({}, role), QVariant());
        QCOMPARE(proxy->data({}, proxyRole), QVariant());

        TestModel other({"w"});
        other.append({2});
        proxy->setSourceModel(&other);
        QCOMPARE(proxy->get(0), QVariantMap({{"w", 2}, {"joined", ""}}));
    }

    void proxyRoleChangeWithoutRows_data()
    {
        QTest::addColumn<int>("sourceRows");
        QTest::newRow("empty source") << 0;
        QTest::newRow("all rows filtered out") << 3;
    }

    void proxyRoleChangeWithoutRows()
    {
        QFETCH(int, sourceRows);

        TestModel source({"v"});
        for (int i = 0; i < sourceRows; ++i)
            source.append({i});

        const auto object = create(R"(
            SortFilterProxyModel {
                property string separator: " "
                sourceModel: source
                filters: RangeFilter { roleName: "v"; minimumValue: 100 }
                proxyRoles: JoinRole { name: "joined"; roleNames: ["v", "v"]; separator: root.separator }
                id: root
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        QCOMPARE(proxy->rowCount(), 0);

        // Fails on a dataChanged with invalid indexes
        QAbstractItemModelTester tester(proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(proxy);
        proxy->setProperty("separator", "-");
        QCOMPARE(recorder.events.filter("dataChanged"), QStringList());

        source.append({100});
        QCOMPARE(proxy->get(0, "joined"), QVariant("100-100"));
        recorder.events.clear();
        proxy->setProperty("separator", "+");
        QCOMPARE(recorder.events.filter("dataChanged"), QStringList({"dataChanged 0-0"}));
        QCOMPARE(proxy->get(0, "joined"), QVariant("100+100"));
    }

    // Nobody calls classBegin() and componentComplete() on a proxy created in C++
    void createdInCpp()
    {
        TestModel source({"v", "group"});
        for (int i = 0; i < 4; ++i)
            source.append({i, i % 2});

        QQmlSortFilterProxyModel proxy;
        QAbstractItemModelTester tester(&proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(&proxy);

        proxy.setSourceModel(&source);
        QCOMPARE(values(&proxy, "v"), QStringList({"0", "1", "2", "3"}));
        QCOMPARE(recorder.events, QStringList({"reset"}));

        source.append({4, 0});
        QCOMPARE(values(&proxy, "v"), QStringList({"0", "1", "2", "3", "4"}));

        qqsfpm::RoleSorter sorter;
        sorter.setRoleName("v");
        sorter.setAscendingOrder(false);
        proxy.appendSorter(&sorter);
        QCOMPARE(values(&proxy, "v"), QStringList({"4", "3", "2", "1", "0"}));

        qqsfpm::RangeFilter filter;
        filter.setRoleName("v");
        filter.setMinimumValue(1);
        proxy.appendFilter(&filter);
        QCOMPARE(values(&proxy, "v"), QStringList({"4", "3", "2", "1"}));

        proxy.setFilterRoleName("group");
        proxy.setFilterValue(0);
        QCOMPARE(values(&proxy, "v"), QStringList({"4", "2"}));

        qqsfpm::JoinRole role;
        role.setName("joined");
        role.setRoleNames({"v", "group"});
        proxy.appendProxyRole(&role);
        QCOMPARE(values(&proxy, "joined"), QStringList({"4 0", "2 0"}));
    }

    // Created in C++, without a QML context
    void expressionItemsWithoutContext()
    {
        TestModel source({"v"});
        source.append({1});

        qqsfpm::ExpressionFilter filter;
        qqsfpm::ExpressionSorter sorter;
        qqsfpm::ExpressionRole role;
        role.setName("expression");

        QQmlSortFilterProxyModel proxy;
        proxy.setSourceModel(&source);
        proxy.appendFilter(&filter);
        proxy.appendSorter(&sorter);
        proxy.appendProxyRole(&role);
        QCOMPARE(proxy.rowCount(), 1);
        QCOMPARE(proxy.get(0, "expression"), QVariant());
    }

    // A proxy under construction in QML has no rows, otherwise views would create delegates also
    // for the rows that are filtered out later
    void noRowsBeforeQmlCompletion()
    {
        TestModel source({"v"});
        for (int i = 0; i < 4; ++i)
            source.append({i});

        m_engine.rootContext()->setContextProperty("source", &source);
        QQmlComponent component(&m_engine);
        component.setData(R"(
            import SortFilterProxyModel
            SortFilterProxyModel {
                sourceModel: source
                filters: RangeFilter { roleName: "v"; minimumValue: 2 }
            })", {});
        const std::unique_ptr<QObject> object(component.beginCreate(m_engine.rootContext()));
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        proxy->setSourceModel(&source);
        QCOMPARE(proxy->rowCount(), 0);

        // Changes made before the completion must not be repeated after it
        qqsfpm::RoleSorter sorter;
        sorter.setRoleName("v");
        sorter.setAscendingOrder(false);
        proxy->setDelayed(true);
        proxy->appendSorter(&sorter);

        QAbstractItemModelTester tester(proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);
        SignalRecorder recorder(proxy);
        component.completeCreate();
        QCOMPARE(values(proxy, "v"), QStringList({"3", "2"}));
        QCoreApplication::processEvents();
        QCOMPARE(recorder.events, QStringList({"inserted 0-1"}));
        proxy->clearSorters();
    }

    void expressionItemAddedLater_data()
    {
        QTest::addColumn<QByteArray>("item");
        QTest::addColumn<QStringList>("before");
        QTest::addColumn<QStringList>("after");

        QTest::newRow("filter") << QByteArray("ExpressionFilter { expression: model.v >= root.external }")
                                << QStringList({"1", "2", "3"}) << QStringList({"2", "3"});
        QTest::newRow("sorter") << QByteArray("ExpressionSorter { expression: root.external === 2 && modelLeft.v > modelRight.v }")
                                << QStringList({"1", "2", "3"}) << QStringList({"3", "2", "1"});
        QTest::newRow("proxy role") << QByteArray("ExpressionRole { name: \"result\"; expression: model.v * root.external }")
                                    << QStringList({"1", "2", "3"}) << QStringList({"2", "4", "6"});
    }

    // Expressions have to follow the properties they use also when added to a complete proxy
    void expressionItemAddedLater()
    {
        QFETCH(QByteArray, item);
        QFETCH(QStringList, before);
        QFETCH(QStringList, after);

        TestModel source({"v"});
        for (int i = 1; i <= 3; ++i)
            source.append({i});

        const auto object = create(R"(
            QtObject {
                id: root
                property int external: 1
                property QtObject proxy: SortFilterProxyModel { sourceModel: source }
                property QtObject item: )" + item + "}", &source);
        QVERIFY(object);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object->property("proxy").value<QObject*>());
        auto* itemObject = object->property("item").value<QObject*>();
        QVERIFY(proxy && itemObject);

        apply(Append, proxy, itemObject);
        const QByteArray roleName = qobject_cast<qqsfpm::ProxyRole*>(itemObject) ? "result" : "v";
        QCOMPARE(values(proxy, roleName), before);

        SignalRecorder recorder(proxy);
        object->setProperty("external", 2);
        QCOMPARE(values(proxy, roleName), after);
        QVERIFY(!recorder.events.isEmpty());
    }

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

    // Filters, sorters and proxy roles find roles by name, also after the role ids change
    void changedRoleIds()
    {
        const auto check = [] (const QQmlSortFilterProxyModel& proxy) {
            QCOMPARE(values(&proxy, "v"), QStringList({"3", "2"}));
            QCOMPARE(values(&proxy, "joined"), QStringList({"3 a", "2 a"}));
            const auto roleNames = proxy.roleNames();
            for (auto it = roleNames.cbegin(); it != roleNames.cend(); ++it)
                QCOMPARE(proxy.roleForName(it.value()), it.key());
        };

        TestModel source({"v", "group"});
        source.reset({{1, "b"}, {2, "a"}, {3, "a"}});

        qqsfpm::RangeFilter filter;
        filter.setRoleName("v");
        filter.setMinimumValue(2);
        qqsfpm::RoleSorter sorter;
        sorter.setRoleName("v");
        sorter.setAscendingOrder(false);
        qqsfpm::JoinRole role;
        role.setName("joined");
        role.setRoleNames({"v", "group"});

        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.appendSorter(&sorter);
        proxy.appendProxyRole(&role);
        QCOMPARE(proxy.roleForName("v"), -1);

        proxy.setSourceModel(&source);
        check(proxy);

        source.reset({"other", "group", "v"}, {{9, "b", 1}, {8, "a", 2}, {7, "a", 3}});
        check(proxy);
        QVERIFY(proxy.roleForName("other") != -1);

        TestModel anotherSource({"group", "v"});
        anotherSource.reset({{"b", 1}, {"a", 2}, {"a", 3}});
        proxy.setSourceModel(&anotherSource);
        check(proxy);
        QCOMPARE(proxy.roleForName("other"), -1);

        role.setName("renamed");
        QCOMPARE(proxy.roleForName("joined"), -1);
        QCOMPARE(values(&proxy, "renamed"), QStringList({"3 a", "2 a"}));

        proxy.setSourceModel(nullptr);
        QCOMPARE(proxy.roleForName("v"), -1);
    }

    // Which role wins is not defined, but it has to be the same one everywhere
    void duplicateRoleNames()
    {
        TestModel source({"v", "v", "other"});
        source.append({1, 2, 3});

        QQmlSortFilterProxyModel proxy;
        proxy.setSourceModel(&source);

        const int role = proxy.roleNames().key("v");
        QCOMPARE(proxy.roleForName("v"), role);
        QCOMPARE(proxy.sourceData(source.index(0), QString("v")), source.data(source.index(0), role));
    }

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

    // Removing one of two entries of the same filter keeps the other one connected
    void sameFilterTwice()
    {
        TestModel source({"id"});
        for (int i = 0; i < 10; ++i)
            source.append({i});

        qqsfpm::IndexFilter filter;
        filter.setMaximumIndex(4);
        QQmlSortFilterProxyModel proxy;
        proxy.appendFilter(&filter);
        proxy.appendFilter(&filter);
        proxy.setSourceModel(&source);
        QCOMPARE(proxy.rowCount(), 5);

        proxy.removeFilter(&filter);
        filter.setMaximumIndex(2);
        QCOMPARE(proxy.rowCount(), 3);
        proxy.removeFilter(&filter);
        QCOMPARE(proxy.rowCount(), 10);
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

    void removedItems_data()
    {
        QTest::addColumn<QByteArray>("container");
        QTest::addColumn<QByteArray>("item");
        QTest::addColumn<QByteArray>("property");
        QTest::addColumn<QVariant>("value");

        const QByteArray filter = "RangeFilter { roleName: \"v\"; minimumValue: 0 }";
        const QByteArray sorter = "RoleSorter { roleName: \"v\" }";
        const QByteArray proxyRole = "JoinRole { name: \"joined\"; roleNames: [\"v\"] }";

        QTest::newRow("filter in proxy") << QByteArray("proxy") << filter << QByteArray("minimumValue") << QVariant(-1);
        for (const char* container : {"allOf", "filterSorter", "filterRole", "switchRole"})
            QTest::addRow("filter in %s", container) << QByteArray(container) << filter << QByteArray("minimumValue") << QVariant(-1);
        QTest::newRow("sorter in proxy") << QByteArray("proxy") << sorter << QByteArray("ascendingOrder") << QVariant(false);
        QTest::newRow("proxy role in proxy") << QByteArray("proxy") << proxyRole << QByteArray("separator") << QVariant("-");
    }

    // Items removed from their container must not affect the proxy any more
    void removedItems()
    {
        QFETCH(QByteArray, container);
        QFETCH(QByteArray, item);
        QFETCH(QByteArray, property);
        QFETCH(QVariant, value);

        TestModel source({"v"});
        for (int i = 0; i < 5; ++i)
            source.append({i});

        const auto object = create(R"(
            QtObject {
                property QtObject proxy: CountingProxyModel {
                    sourceModel: source
                    filters: AllOf { id: allOfFilter }
                    sorters: FilterSorter { id: sorter }
                    proxyRoles: [
                        FilterRole { id: role; name: "filterRole" },
                        SwitchRole { id: switchingRole; name: "switchRole" }
                    ]
                }
                property QtObject allOf: allOfFilter
                property QtObject filterSorter: sorter
                property QtObject filterRole: role
                property QtObject switchRole: switchingRole
                property QtObject item: )" + item + "}", &source);
        QVERIFY(object);
        auto* proxy = qobject_cast<CountingProxyModel*>(object->property("proxy").value<QObject*>());
        auto* containerObject = object->property(container).value<QObject*>();
        auto* itemObject = object->property("item").value<QObject*>();
        QVERIFY(proxy && containerObject && itemObject);
        SignalRecorder recorder(proxy);

        // Changes the item and changes it back
        const auto callsForChange = [&] {
            const QVariant initial = itemObject->property(property);
            proxy->rowCount();
            proxy->calls = 0;
            recorder.events.clear();
            itemObject->setProperty(property, value);
            itemObject->setProperty(property, initial);
            proxy->rowCount();
            return proxy->calls;
        };

        apply(Append, containerObject, itemObject);
        const int calls = callsForChange();
        QVERIFY(calls > 0);

        apply(Remove, containerObject, itemObject);
        QCOMPARE(callsForChange(), 0);
        QCOMPARE(recorder.events, QStringList());

        apply(Append, containerObject, itemObject);
        QCOMPARE(callsForChange(), calls);

        apply(Clear, containerObject, itemObject);
        QCOMPARE(callsForChange(), 0);
        QCOMPARE(recorder.events, QStringList());
    }

    // The container must not touch a filter that was destroyed while it was on the list
    void clearFiltersAfterDestruction()
    {
        TestModel source({"v"});
        source.append({1});
        auto filter = create("RangeFilter { roleName: \"v\"; minimumValue: 2 }");
        const auto object = create("SortFilterProxyModel { sourceModel: source }", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy && filter);

        proxy->appendFilter(qobject_cast<qqsfpm::Filter*>(filter.get()));
        QCOMPARE(proxy->rowCount(), 0);
        filter.reset();
        proxy->clearFilters();
        QCOMPARE(proxy->rowCount(), 1);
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

    void randomized_data()
    {
        QTest::addColumn<bool>("delayed");
        QTest::addColumn<bool>("keySorters");
        QTest::addColumn<int>("seed");

        // Fixed seeds keep the default run reproducible; set SFPM_TEST_SEEDS for a longer one
        const int seeds = qMax(5, qEnvironmentVariableIntValue("SFPM_TEST_SEEDS"));
        for (int seed = 0; seed < seeds; ++seed) {
            for (bool keySorters : {false, true}) {
                const char* suffix = keySorters ? ", KeySorters" : "";
                QTest::addRow("immediate, seed %d%s", seed, suffix) << false << keySorters << seed;
                QTest::addRow("delayed, seed %d%s", seed, suffix) << true << keySorters << seed;
            }
        }
    }

    // Random changes of the source, the filters, the sorter and the proxy role; the content has to
    // match a result computed independently, QAbstractItemModelTester must not complain and rows
    // must not appear or disappear in layoutChanged.
    void randomized()
    {
        QFETCH(bool, delayed);
        QFETCH(bool, keySorters);
        QFETCH(int, seed);

        QRandomGenerator generator(static_cast<quint32>(seed));
        const auto random = [&generator](int limit) { return generator.bounded(limit); };

        int nextId = 0;
        const auto newRow = [&] { return TestModel::Row{nextId++, random(20), 0}; };

        TestModel source({"id", "v", "other"});
        for (int i = 0; i < 30; ++i)
            source.append(newRow());

        const auto object = create(QByteArray(R"(
            SortFilterProxyModel {
                id: root
                property int minimum: 0
                property int divisor: 1
                property bool ascending: true
                sourceModel: source
                proxyRoles: ExpressionRole { name: "remainder"; expression: model.v % root.divisor }
                filters: [
                    RangeFilter { roleName: "v"; minimumValue: minimum },
                    ValueFilter { roleName: "remainder"; value: 0 }
                ]
                sorters: [)") + QByteArray(keySorters ? R"(
                    KeySorter { key: root.ascending ? model.v : -model.v },
                    KeySorter { key: "id " + String(model.id).padStart(5, "0") })" : R"(
                    RoleSorter { roleName: "v"; ascendingOrder: ascending },
                    RoleSorter { roleName: "id" })") + R"(
                ]
            })", &source);
        auto* proxy = qobject_cast<QQmlSortFilterProxyModel*>(object.get());
        QVERIFY(proxy);
        proxy->setDelayed(delayed);

        QAbstractItemModelTester tester(proxy, QAbstractItemModelTester::FailureReportingMode::QtTest);

        SignalRecorder recorder(proxy);

        int minimum = 0;
        int divisor = 1;
        bool ascending = true;

        const auto changeFilter = [&] {
            minimum = random(10);
            proxy->setProperty("minimum", minimum);
        };
        const auto changeSorter = [&] {
            ascending = !ascending;
            proxy->setProperty("ascending", ascending);
        };
        const auto changeProxyRole = [&] {
            divisor = 1 + random(3);
            proxy->setProperty("divisor", divisor);
        };
        const auto expectedIds = [&] {
            QList<TestModel::Row> rows;
            for (const TestModel::Row& row : source.rows()) {
                if (row.at(1).toInt() >= minimum && row.at(1).toInt() % divisor == 0)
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
            const int operation = random(11);

            if (operation == 0) {
                source.insert(random(count + 1), newRow());
            } else if (operation == 1 && row >= 0) {
                source.remove(row);
            } else if (operation == 2 && row >= 0) {
                // QSortFilterProxyModel turns it into layoutChanged and filters all rows again, so
                // a filter change that is still delayed would be visible there
                QCoreApplication::processEvents();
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
            } else if (operation == 8) {
                changeProxyRole();
            } else if (operation == 9) {
                changeSorter();
                changeProxyRole();
                changeFilter();
            } else if (operation == 10 && random(10) == 0) {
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
            QCOMPARE(recorder.rowCountChangesInLayoutChanged, 0);
            const QStringList ids = values(proxy, "id");
            const QStringList expected = expectedIds();
            QVERIFY2(ids == expected, qPrintable(QStringLiteral("step %1, operation %2: got %3, expected %4")
                .arg(step).arg(operation).arg(ids.join(','), expected.join(','))));
        }
    }
};

QTEST_GUILESS_MAIN(TestSignals)

#include "tst_signals.moc"
