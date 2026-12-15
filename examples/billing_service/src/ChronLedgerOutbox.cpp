#include "generated/cpp/service/BillingService/endpoints/ChronLedgerOutbox.hpp"

#include "BillingService.hpp"

#include <boxpp/service/chron/ChronResult.hpp>

// chron/ledger_outbox (every 5 s): posts what the ledger is still owed, 100 rows a run. A handler posts
// its own rows right after it commits; this is for the ones the ledger didn't answer then.

BOXPP_CHRON(BillingService, BillingService& service)
{
  return boxpp::ChronResult::of(service.deliverLedgerOutbox());
}
