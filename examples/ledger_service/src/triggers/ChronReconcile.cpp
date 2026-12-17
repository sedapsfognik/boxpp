#include "generated/cpp/service/LedgerService/endpoints/ChronReconcile.hpp"

#include "service/LedgerService.hpp"

// Scheduled job `chron/reconcile` (every minute, and once at startup): re-checks the ledger's
// invariants (LedgerService::reconcile, LedgerServiceReconcile.cpp). A violation, or a database
// that can't be read, fails the run (logged); the job stays scheduled either way.

BOXPP_CHRON(LedgerService, LedgerService& service)
{
  return boxpp::ChronResult::of(service.reconcile());
}
