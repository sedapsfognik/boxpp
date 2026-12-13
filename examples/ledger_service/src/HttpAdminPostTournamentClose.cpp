#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentClose.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournament/close on the `admin` server - the tournament is over: what is left in the pool → the house.
// TournamentPoolClose: the pool's rest → house_fee_income; pool and issuer closed.

namespace
{
Receipt post(const TournamentClosed& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::tournament::closed(ledger_service::meta(ledger_api::UpdateBalanceReason::TournamentClosed),
                                                                        ledger_service::unitOf(*body.money_config()),
                                                                        ledger_service::unitOf(*body.chip_config()),
                                                                        body.tournament_id().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentClosed, items)
{
  return ledger_service::each<Result>(items, post);
}
