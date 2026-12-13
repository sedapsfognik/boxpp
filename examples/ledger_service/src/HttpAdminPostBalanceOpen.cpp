#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostBalanceOpen.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /balance/open on the `admin` server - a balance that comes from outside the ledger's history.
// BalanceOpened (Initial, PresavedBalance): house_opening_balance → available.

namespace
{
Receipt post(const BalanceOpened& body) noexcept
{
  return ledger_service::answer(ledger::templates::balance::opened(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, BalanceOpened, items)
{
  return ledger_service::each<Result>(items, post);
}
