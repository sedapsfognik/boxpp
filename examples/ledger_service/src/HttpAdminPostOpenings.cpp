#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostOpenings.hpp"

#include "ledger/templates/chart.h"
#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /openings on the `admin` server - a balance that comes from outside the ledger's history.
// Initial and PresavedBalance: migration_opening → available.

BOXPP_HTTP(LedgerService, Opening, body)
{
  const auto account = ledger::chart::playerKey(ledger::AccountType::PlayerAvailable, body->player().value(), ledger_service::unitOf(*body->funds()));
  return ledger_service::answer(ledger::templates::ops::openingBalance(
    ledger_service::meta(body->reason()), account, ledger_service::fundsOf(*body->funds()), body->idempotency_key().value()));
}
