#include "service/reconcile/Reconciliation.hpp"

#include <utility>

namespace ledger
{

Reconciliation::Reconciliation(ReconcileOptions options, OwnerExists exists) noexcept : ReconcileOptions(std::move(options)), ownerExists(std::move(exists))
{
}

} // namespace ledger
