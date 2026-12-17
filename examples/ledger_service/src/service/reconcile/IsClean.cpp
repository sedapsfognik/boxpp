#include "service/reconcile/IsClean.hpp"

namespace ledger
{

bool isClean(const ReconcileReport& report) noexcept
{
  return report.violations().empty() && !report.error();
}

} // namespace ledger
