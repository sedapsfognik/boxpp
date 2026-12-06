#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedTopUps.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /managed/top_ups on the `admin` server - top up a house-managed player.
// ManagedPlayerTopUp: house_managed_float → available.

BOXPP_HTTP(LedgerService, ManagedTopUp, body)
{
  return ledger_service::answer(ledger::templates::promo::managedFloat(ledger_service::meta(ledger_api::UpdateBalanceReason::ManagedPlayerTopUp),
                                                                       body->player().value(),
                                                                       ledger_service::fundsOf(*body->funds()),
                                                                       body->idempotency_key().value()));
}
