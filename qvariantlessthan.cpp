#include "qvariantlessthan.h"

namespace qqsfpm {

/*!
    \brief Less-than operator for generic QVariants, based on QVariant::compare
*/
bool lessThan(const QVariant &lhs, const QVariant &rhs)
{
    return QPartialOrdering::Less == QVariant::compare(lhs, rhs);
}

} // namespace qqsfpm
