#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentRefund.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournament/refund on the `admin` server - buy-in and fee back, chips burned.
// TournamentLogicErrorRestore and the tournament part of MaintenanceRestore.

namespace
{
Receipt post(const TournamentRefunded& body) noexcept
{
  return ledger_service::answer(ledger::templates::tournament::refunded(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentRefunded, items)
{
  return ledger_service::each<Result>(items, post);
}
