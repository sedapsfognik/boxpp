#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsClose.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournaments/close on the `admin` server - the tournament is over: what is left in the pool → the house.
// TournamentPoolClose: the pool's rest → house_fee_income; pool and issuer closed.

BOXPP_HTTP(LedgerService, TournamentClose, body)
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::tournaments::close(ledger_service::meta(ledger_api::UpdateBalanceReason::TournamentPoolClose),
                                                                        ledger_service::unitOf(*body->money_config()),
                                                                        ledger_service::unitOf(*body->chip_config()),
                                                                        body->tournament().value())));
}
