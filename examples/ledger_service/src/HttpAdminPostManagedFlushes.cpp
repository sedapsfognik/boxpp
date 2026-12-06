#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedFlushes.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /managed/flushes on the `admin` server - take all of a house-managed player's money back.
// ManagedPlayerFlushBalance: all of available → house_managed_float.

BOXPP_HTTP(LedgerService, ManagedFlush, body)
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::promo::managedFlush(ledger_service::meta(ledger_api::UpdateBalanceReason::ManagedPlayerFlushBalance),
                                                                         body->player().value(),
                                                                         ledger_service::unitOf(*body->money_config()),
                                                                         body->idempotency_key().value())));
}
