#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedTopUps.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /managed/top_ups on the `admin` server - top up a house-managed player.
// ManagedPlayerTopUp: house_managed_float → available.

// clang-format off
BOXPP_HTTP(LedgerService, ManagedTopUp, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::promo::managedFloat(ledger_service::meta(ledger_api::UpdateBalanceReason::ManagedPlayerTopUp), body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()),
      body->amount().value(), body->idempotency_key().value())));
}
