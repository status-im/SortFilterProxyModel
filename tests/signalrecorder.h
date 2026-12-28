#ifndef SIGNALRECORDER_H
#define SIGNALRECORDER_H

#include <QAbstractItemModel>
#include <QStringList>

// Records the signals of a model in order. Unlike QAbstractItemModelTester it also notices when the
// row count changes within layoutChanged, which is not allowed: rows have to be added and removed
// with rowsInserted and rowsRemoved.
class SignalRecorder : public QObject
{
    Q_OBJECT

public:
    explicit SignalRecorder(QAbstractItemModel* model, QObject* parent = nullptr) : QObject(parent)
    {
        connect(model, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex&, int first, int last) {
            events << QStringLiteral("inserted %1-%2").arg(first).arg(last);
        });
        connect(model, &QAbstractItemModel::rowsRemoved, this, [this](const QModelIndex&, int first, int last) {
            events << QStringLiteral("removed %1-%2").arg(first).arg(last);
        });
        connect(model, &QAbstractItemModel::dataChanged, this,
                [this](const QModelIndex& topLeft, const QModelIndex& bottomRight) {
            events << QStringLiteral("dataChanged %1-%2").arg(topLeft.row()).arg(bottomRight.row());
        });
        connect(model, &QAbstractItemModel::modelReset, this, [this] {
            events << QStringLiteral("reset");
        });
        connect(model, &QAbstractItemModel::layoutAboutToBeChanged, this, [this, model] {
            m_rowCountBeforeLayoutChange = model->rowCount();
        });
        connect(model, &QAbstractItemModel::layoutChanged, this,
                [this, model](const QList<QPersistentModelIndex>&, QAbstractItemModel::LayoutChangeHint hint) {
            events << (hint == QAbstractItemModel::VerticalSortHint ? QStringLiteral("layoutChanged sort")
                                                                    : QStringLiteral("layoutChanged"));
            if (model->rowCount() != m_rowCountBeforeLayoutChange)
                ++rowCountChangesInLayoutChanged;
        });
    }

    QStringList events;
    int rowCountChangesInLayoutChanged = 0;

private:
    int m_rowCountBeforeLayoutChange = 0;
};

#endif // SIGNALRECORDER_H
