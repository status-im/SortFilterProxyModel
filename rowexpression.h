#ifndef ROWEXPRESSION_H
#define ROWEXPRESSION_H

#include <QHash>
#include <QModelIndex>
#include <QQmlScriptString>
#include <QVariant>

#include <functional>
#include <memory>
#include <optional>

namespace qqsfpm {

class QQmlSortFilterProxyModel;

// A source row given to an expression. Reads a role when the expression uses it, and only once.
struct ExpressionRow
{
    const QQmlSortFilterProxyModel& proxyModel;
    QModelIndex sourceIndex;
    QList<std::pair<int, QVariant>> values = {}; // the roles read so far

    QVariant value(int role);
};

// The expression of an ExpressionFilter, ExpressionSorter or ExpressionRole
class RowExpression
{
public:
    enum Names {
        Model, // the roles as properties of "model" and as names on their own
        ModelLeftAndRight // the roles as properties of "modelLeft" and "modelRight"
    };

    // changed is called when a property used by the expression changes, other than the data of the row
    RowExpression(QObject* owner, Names names, std::function<void()> changed);
    ~RowExpression();

    void setScript(const QQmlScriptString& script);
    void setRoles(const QHash<int, QByteArray>& roles);

    // Empty when the expression fails. The second row is only for ModelLeftAndRight.
    std::optional<QVariant> evaluate(ExpressionRow& row, ExpressionRow* right = nullptr);
    bool evaluateBool(bool resultOnError, ExpressionRow& row, ExpressionRow* right = nullptr);

    void warnAboutResult(const char* expectedType) const;

private:
    struct State;

    void update();
    void warn(const QByteArray& message) const;

    QObject* m_owner;
    Names m_names;
    std::function<void()> m_changed;
    QQmlScriptString m_script;
    QHash<int, QByteArray> m_roles;
    bool m_rolesKnown = false;
    bool m_negativeResultWarned = false;
    std::shared_ptr<State> m_state;
};

}

#endif // ROWEXPRESSION_H
