#include "ledger/reconcile/Clean.hpp"

namespace ledger
{

bool clean(const ReconcileReport& report) noexcept
{
  return report.violations().empty() && !report.error();
}

} // namespace ledger
