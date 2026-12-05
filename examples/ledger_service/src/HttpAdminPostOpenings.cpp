#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostOpenings.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/chart.h"
#include "ledger/templates/other.h"

// POST /openings on the `admin` server - a balance that comes from outside the ledger's history.
// Initial and PresavedBalance: migration_opening → available.

// clang-format off
BOXPP_HTTP(LedgerService, Opening, body)
// clang-format on
{
  const auto account = ledger::chart::playerKey(ledger::chart::acct::PlayerAvailable, body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()));
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::ops::openingBalance(ledger_service::meta(body->reason()), account, body->amount().value(), body->idempotency_key().value())));
}
