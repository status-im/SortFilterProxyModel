#include "rowexpression.h"
#include "qqmlsortfilterproxymodel.h"

#include <QJSEngine>
#include <QMap>
#include <QMetaMethod>
#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QScopeGuard>
#include <QUrl>

#include <cstdlib>
#include <utility>

#include <private/qmetaobjectbuilder_p.h>

namespace qqsfpm {

namespace {

const int IndexRole = -1; // stands for "index", which is not a role of the source

// The row that is evaluated now, none when the expression only looks for its dependencies
struct CurrentRow
{
    ExpressionRow* row = nullptr;
    const QList<int>* roles = nullptr; // in the order of the names

    QVariant value(int i) const
    {
        const int role = roles ? roles->at(i) : IndexRole;
        if (!row)
            return role == IndexRole && roles ? QVariant(-1) : QVariant();
        return role == IndexRole ? row->sourceIndex.row() : row->value(role);
    }
};

// Has a property for each name, which reads the role from the current row
class RowObject : public QObject
{
public:
    RowObject(const QStringList& names, const CurrentRow& row)
        : m_row(row), m_count(int(names.size()))
    {
        QMetaObjectBuilder builder;
        builder.setClassName("qqsfpm::RowObject");
        builder.setSuperClass(&QObject::staticMetaObject);
        // Without it the QML engine keeps data about the meta object after it is deleted
        builder.setFlags(DynamicMetaObject);
        for (const QString& name : names) {
            auto property = builder.addProperty(name.toUtf8(), "QVariant", QMetaType::fromType<QVariant>());
            property.setReadable(true);
            property.setWritable(true); // assigning does nothing, but is not an error
            property.setConstant(true);
        }
        m_metaObject.reset(builder.toMetaObject());
        QJSEngine::setObjectOwnership(this, QJSEngine::CppOwnership);
    }

    const QMetaObject* metaObject() const override { return m_metaObject.get(); }

    int qt_metacall(QMetaObject::Call call, int id, void** arguments) override
    {
        id = QObject::qt_metacall(call, id, arguments);
        if (id < 0)
            return id;
        switch (call) {
        case QMetaObject::ReadProperty:
            if (id < m_count)
                *static_cast<QVariant*>(arguments[0]) = value(id);
            return id - m_count;
        case QMetaObject::WriteProperty:
        case QMetaObject::ResetProperty:
        case QMetaObject::BindableProperty:
        case QMetaObject::RegisterPropertyMetaType:
            return id - m_count;
        default:
            return id;
        }
    }

protected:
    virtual QVariant value(int i) const { return m_row.value(i); }

private:
    struct Free { void operator()(QMetaObject* metaObject) const { std::free(metaObject); } };

    const CurrentRow& m_row;
    const int m_count;
    std::unique_ptr<QMetaObject, Free> m_metaObject;
};

// Read by the getters of "model", "modelLeft" and "modelRight"
class RowReader : public RowObject
{
public:
    RowReader(const QStringList& names, const CurrentRow& row, QJSEngine* engine)
        : RowObject(names, row), m_engine(engine)
    {
    }

protected:
    QVariant value(int i) const override
    {
        const QVariant value = RowObject::value(i);
        switch (value.typeId()) {
        case QMetaType::UnknownType:
        case QMetaType::Bool:
        case QMetaType::Int:
        case QMetaType::UInt:
        case QMetaType::LongLong:
        case QMetaType::ULongLong:
        case QMetaType::Double:
        case QMetaType::QString:
            return value;
        case QMetaType::QUrl: {
            // Qt 6.8 creates a URL object, with properties like "host", only for a QUrl in a map
            const QString name = QStringLiteral("url");
            return QVariant::fromValue(m_engine->toScriptValue(QVariantMap{{name, value}}).property(name));
        }
        default:
            // A list read from a property would change with the current row
            return QVariant::fromValue(m_engine->toScriptValue(value));
        }
    }

private:
    QJSEngine* const m_engine;
};

// The objects that give access to the roles. Creating them is slow, so all expressions of an engine
// with the same role names share them.
class RowAccess : public QObject
{
    Q_OBJECT

public:
    RowAccess(const QStringList& names, const QJSValue& createModel, QJSEngine* engine, QObject* parent)
        : QObject(parent), object(names, rows[0])
    {
        QJSValue jsNames = engine->newArray(uint(names.size()));
        QStringList properties;
        for (int i = 0; i < names.size(); ++i) {
            jsNames.setProperty(quint32(i), names.at(i));
            properties.append(QStringLiteral("p%1").arg(i));
        }
        for (int i = 0; i < 2; ++i) {
            m_readers[i] = std::make_unique<RowReader>(properties, rows[i], engine);
            models[i] = createModel.call({engine->newQObject(m_readers[i].get()), jsNames});
        }
    }

    CurrentRow rows[2]; // for "model" or "modelLeft", and for "modelRight"
    QJSValue models[2];
    // For the names used without "model". It is a context object, because setting a context
    // property for each role would need the values of all of them.
    RowObject object;

private:
    // Read by the getters of the models. The names of the properties do not depend on the roles.
    std::unique_ptr<RowReader> m_readers[2];
};

class RowAccessCache : public QObject
{
    Q_OBJECT

public:
    explicit RowAccessCache(QJSEngine* engine)
        : QObject(engine)
        // A getter with a fixed property name is faster than one that calls a method or uses reader[name]
        , m_createModel(engine->evaluate(QStringLiteral(R"(
            (function(reader, names) {
                const model = {}
                names.forEach((name, i) => Object.defineProperty(model, name, {
                    enumerable: true, set: () => {},
                    get: Function("reader", "return () => reader.p" + i)(reader)
                }))
                return Object.preventExtensions(model)
            }))")))
    {
    }

    static RowAccess* get(QJSEngine* engine, const QStringList& names)
    {
        auto* cache = engine->findChild<RowAccessCache*>(Qt::FindDirectChildrenOnly);
        if (!cache)
            cache = new RowAccessCache(engine);
        RowAccess*& access = cache->m_accesses[names];
        if (!access)
            access = new RowAccess(names, cache->m_createModel, engine, cache);
        return access;
    }

private:
    QJSValue m_createModel;
    QHash<QStringList, RowAccess*> m_accesses;
};

// Whether the QML engine finds the name in the object: its own members, those of every JavaScript object
// ("constructor") and the ones the engine adds to a QObject
bool hasMember(const QObject* object, const QJSValue& jsObject, const QString& nameString)
{
    if (jsObject.hasProperty(nameString) || nameString == QLatin1String("destroy"))
        return true;

    const QByteArray name = nameString.toUtf8();
    const QMetaObject* metaObject = object->metaObject();
    if (metaObject->indexOfProperty(name) >= 0)
        return true;
    for (int i = 0; i < metaObject->methodCount(); ++i) {
        if (metaObject->method(i).name() == name)
            return true;
    }
    return false;
}

}

QVariant ExpressionRow::value(int role)
{
    for (const auto& known : std::as_const(values)) {
        if (known.first == role)
            return known.second;
    }
    const QVariant value = proxyModel.sourceData(sourceIndex, role);
    values.append({role, value});
    return value;
}

struct RowExpression::State
{
    QPointer<RowAccess> access; // owned by the engine
    QList<int> roles;
    // Names that the filter or proxy role also has as its own members, for example "name". These
    // hide the ones of a context object, so they have to be context properties, set for each row.
    QList<std::pair<int, QString>> hiddenNames;
    std::unique_ptr<QQmlContext> context;
    std::unique_ptr<QQmlContext> rowContext; // only when there are hidden names
    std::unique_ptr<QQmlExpression> tracker; // evaluated without a row, notifies about changes
    std::unique_ptr<QQmlExpression> expression; // evaluated for the rows
    bool tracking = false;

    // Makes the rows current until the returned guard is destroyed: reading a role
    // can evaluate another expression, or this one again
    [[nodiscard]] auto enter(ExpressionRow* row, ExpressionRow* right)
    {
        return qScopeGuard([access = access,
                            left = std::exchange(access->rows[0], {row, &roles}),
                            right = std::exchange(access->rows[1], {right, &roles})] {
            if (!access)
                return;
            access->rows[0] = left;
            access->rows[1] = right;
        });
    }

    void setHiddenNames(QQmlContext* target) const
    {
        for (const auto& name : hiddenNames)
            target->setContextProperty(name.second, access->rows[0].value(name.first));
    }

    // Finds the properties that the expression uses now
    void track()
    {
        if (!access || tracking) // tracking: the expression changes a property that it uses
            return;
        tracking = true;
        const auto guard = enter(nullptr, nullptr);
        tracker->evaluate();
        tracking = false;
    }
};

RowExpression::RowExpression(QObject* owner, Names names, std::function<void()> changed)
    : m_owner(owner), m_names(names), m_changed(std::move(changed))
{
}

RowExpression::~RowExpression() = default;

void RowExpression::setScript(const QQmlScriptString& script)
{
    m_script = script;
    m_negativeResultWarned = false;
    if (m_rolesKnown)
        update();
}

void RowExpression::setRoles(const QHash<int, QByteArray>& roles)
{
    const bool changed = !m_rolesKnown || m_roles != roles;
    m_roles = roles; // also when equal: shared data makes the next comparison fast
    m_rolesKnown = true;
    if (changed)
        update();
}

void RowExpression::update()
{
    m_state.reset();
    QQmlContext* ownerContext = qmlContext(m_owner);
    if (m_script.isEmpty() || !ownerContext || !ownerContext->engine())
        return;

    QMap<QString, int> rolesByName;
    for (auto it = m_roles.cbegin(); it != m_roles.cend(); ++it)
        rolesByName.insert(QString::fromUtf8(it.value()), it.key());
    rolesByName.insert(QStringLiteral("index"), IndexRole);
    const QStringList names = rolesByName.keys();

    const auto state = std::make_shared<State>();
    state->access = RowAccessCache::get(ownerContext->engine(), names);
    state->roles = rolesByName.values();

    if (m_names == Model) {
        const QJSValue jsObject = ownerContext->engine()->newObject();
        for (int i = 0; i < names.size(); ++i) {
            if (hasMember(m_owner, jsObject, names.at(i)))
                state->hiddenNames.append({i, names.at(i)});
        }
    }

    const auto createContext = [&] {
        auto context = std::make_unique<QQmlContext>(ownerContext);
        if (m_names == Model) {
            context->setContextObject(&state->access->object);
            context->setContextProperty(QStringLiteral("model"), QVariant::fromValue(state->access->models[0]));
        } else {
            context->setContextProperty(QStringLiteral("modelLeft"), QVariant::fromValue(state->access->models[0]));
            context->setContextProperty(QStringLiteral("modelRight"), QVariant::fromValue(state->access->models[1]));
        }
        return context;
    };

    const auto guard = state->enter(nullptr, nullptr);
    state->context = createContext();
    state->setHiddenNames(state->context.get());
    if (!state->hiddenNames.isEmpty())
        state->rowContext = createContext();

    state->tracker = std::make_unique<QQmlExpression>(m_script, state->context.get());
    QObject::connect(state->tracker.get(), &QQmlExpression::valueChanged, m_owner, [this] {
        // With the new value the expression can use other properties, for example after a condition
        if (const auto state = m_state) // a copy, the expression can cause an update
            state->track();
        m_changed();
    });
    state->tracker->setNotifyOnValueChanged(true);
    state->expression = std::make_unique<QQmlExpression>(
        m_script, state->rowContext ? state->rowContext.get() : state->context.get());

    m_state = state;
    state->track();
}

std::optional<QVariant> RowExpression::evaluate(ExpressionRow& row, ExpressionRow* right)
{
    const auto roles = row.proxyModel.roleNames();
    if (!m_rolesKnown || !m_roles.isSharedWith(roles))
        setRoles(roles);

    const auto state = m_state; // the expression can cause an update
    if (!state || !state->access)
        return QVariant();

    const auto guard = state->enter(&row, right);
    state->setHiddenNames(state->rowContext.get());

    QVariant result = state->expression->evaluate();
    const bool failed = state->expression->hasError();
    if (failed)
        qWarning() << state->expression->error();

    // The object is reused for other rows, return a copy of the data
    if (!failed && result.metaType() == QMetaType::fromType<QJSValue>()) {
        const auto value = result.value<QJSValue>();
        if (state->access && (value.strictlyEquals(state->access->models[0])
                              || value.strictlyEquals(state->access->models[1])))
            result = value.toVariant();
    }

    if (failed)
        return std::nullopt;
    return result;
}

bool RowExpression::evaluateBool(bool resultOnError, ExpressionRow& row, ExpressionRow* right)
{
    const auto result = evaluate(row, right);
    if (!result)
        return resultOnError;

    const int type = result->typeId();
    if (right && !m_negativeResultWarned && (type == QMetaType::Int || type == QMetaType::Double) && result->toDouble() < 0) {
        m_negativeResultWarned = true;
        warn("The expression returned a negative number. It should return true when the left row is before the right one, otherwise false");
    }
    if (result->canConvert<bool>())
        return result->toBool();

    warnAboutResult("bool");
    return resultOnError;
}

void RowExpression::warnAboutResult(const char* expectedType) const
{
    warn(QByteArray("Can't convert result to ") + expectedType);
}

void RowExpression::warn(const QByteArray& message) const
{
    if (const auto state = m_state) {
        qWarning("%s:%i:%i : %s",
                 state->expression->sourceFile().toUtf8().data(),
                 state->expression->lineNumber(),
                 state->expression->columnNumber(),
                 message.data());
    }
}

}

#include "rowexpression.moc"
