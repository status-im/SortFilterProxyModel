#ifndef QVARIANTLESSTHAN_H
#define QVARIANTLESSTHAN_H

#include <QVariant>

namespace qqsfpm {

bool lessThan(const QVariant &lhs, const QVariant &rhs);

// For sorting: negative, zero or positive. Missing values (undefined, null, NaN) are after all others.
int compareForSorting(const QVariant& left, const QVariant& right);

} // namespace qqsfpm

#endif // QVARIANTLESSTHAN_H
