#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostBalanceOpen.hpp"

#include "ledger/templates/chart.h"
#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /balance/open on the `admin` server - a balance that comes from outside the ledger's history.
// BalanceOpened (Initial, PresavedBalance): house_opening_balance → available.

namespace
{
Receipt post(const BalanceOpened& body) noexcept
{
  const auto account = ledger::chart::playerKey(ledger::AccountType::PlayerAvailable, body.player_id().value(), ledger_service::unitOf(*body.funds()));
  return ledger_service::answer(
    ledger::templates::balance::opened(ledger_service::meta(body.reason()), account, ledger_service::fundsOf(*body.funds()), body.idempotency_key().value()));
}
} // namespace

BOXPP_HTTP(LedgerService, BalanceOpened, items)
{
  return ledger_service::each<Result>(items, post);
}
