#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsClose.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /tournaments/close on the `admin` server - the tournament is over: what is left in the pool → the house.
// TournamentPoolClose: the pool's rest → house_fee_income; pool and issuer closed.

// clang-format off
BOXPP_HTTP(LedgerService, TournamentClose, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::tournaments::close(ledger_service::meta(ledger_api::UpdateBalanceReason::TournamentPoolClose), ledger_service::unitOf(body->currency()), ledger_service::chipsOf(body->currency()), body->tournament().value())));
}
