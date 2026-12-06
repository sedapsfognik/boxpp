#include "generated/cpp/service/LedgerService/endpoints/ChronReconcile.hpp"

#include "src/Ledger.hpp"

// Scheduled job `chron/reconcile` (every minute, and once at startup): re-checks the ledger's
// invariants I1-I11 — postings contiguous and summing to each balance, every entry balanced, money
// conserved per currency, rake points equal to the rake, … — incrementally from each account's last
// verified checkpoint. A violation means something wrote around the engine: it is logged, never
// "fixed". A database that can't be read fails the run.

BOXPP_CHRON(LedgerService)
{
  return ledger_service::reconcile();
}
