#ifndef PROXYTEST_H
#define PROXYTEST_H

#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QtTest>

#include <functional>
#include <memory>

#include "qqmlsortfilterproxymodel.h"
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

// Base of the C++ tests
class ProxyTest : public QObject
{
    Q_OBJECT

protected:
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

private Q_SLOTS:
    void initTestCase()
    {
        qmlRegisterType<CountingProxyModel>("SortFilterProxyModelTests", 1, 0, "CountingProxyModel");
    }
};

#endif // PROXYTEST_H
