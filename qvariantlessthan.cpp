#include "qvariantlessthan.h"

namespace qqsfpm {

namespace {

template <typename T>
bool lessThan(const QVariant& lhs, const QVariant& rhs)
{
    return *static_cast<const T*>(lhs.constData()) < *static_cast<const T*>(rhs.constData());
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

} // namespace qqsfpm
