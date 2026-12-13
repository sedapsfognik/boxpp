#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentCashOut.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournament/cash_out on the `admin` server - the player leaves the tournament table: their chips are burned.
// TournamentCashout: player_in_play(session) → tournament_chip_issuer(t), closed.

namespace
{
Receipt post(const TournamentCashedOut& body) noexcept
{
  return ledger_service::answer(ledger::templates::tournament::cashedOut(ledger_service::meta(ledger_api::UpdateBalanceReason::TournamentCashout), body));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentCashedOut, items)
{
  return ledger_service::each<Result>(items, post);
}
