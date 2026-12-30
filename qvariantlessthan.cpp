#include "qvariantlessthan.h"

#include <cmath>

namespace qqsfpm {

namespace {

template <typename T>
bool lessThan(const QVariant& lhs, const QVariant& rhs)
{
    return *static_cast<const T*>(lhs.constData()) < *static_cast<const T*>(rhs.constData());
}

template <typename T>
int compareNumbers(const QVariant& left, const QVariant& right)
{
    return lessThan<T>(left, right) ? -1 : lessThan<T>(right, left) ? 1 : 0;
}

bool isMissing(const QVariant& value)
{
    return value.isNull() || (value.typeId() == QMetaType::Double && std::isnan(value.toDouble()));
}

}

// Less-than operator for generic QVariants, based on QVariant::compare
bool lessThan(const QVariant &lhs, const QVariant &rhs)
{
    // The same result for common numbers, without the type conversions of QVariant::compare
    if (lhs.metaType() == rhs.metaType()) {
        switch (lhs.typeId()) {
        case QMetaType::Int:
            return lessThan<int>(lhs, rhs);
        case QMetaType::LongLong:
            return lessThan<qlonglong>(lhs, rhs);
        case QMetaType::Double:
            return lessThan<double>(lhs, rhs);
        default:
            break;
        }
    }
    return QPartialOrdering::Less == QVariant::compare(lhs, rhs);
}

int compareForSorting(const QVariant& left, const QVariant& right)
{
    const bool sameType = left.metaType() == right.metaType();
    if (sameType && left.typeId() == QMetaType::Int)
        return compareNumbers<int>(left, right);
    if (sameType && left.typeId() == QMetaType::LongLong)
        return compareNumbers<qlonglong>(left, right);

    // QVariant::compare finds no order for them. As equal to all other values they would leave the
    // rows unsorted.
    const bool leftMissing = isMissing(left);
    const bool rightMissing = isMissing(right);
    if (leftMissing || rightMissing)
        return int(leftMissing) - int(rightMissing);

    if (sameType && left.typeId() == QMetaType::Double)
        return compareNumbers<double>(left, right);

    const QPartialOrdering order = QVariant::compare(left, right);
    return order == QPartialOrdering::Less ? -1 : order == QPartialOrdering::Greater ? 1 : 0;
}

} // namespace qqsfpm
