#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsChips.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournaments/chips on the `admin` server - issue or burn tournament chips.
// Chips: tournament_chip_issuer(t) ↔ player_in_play(session).

BOXPP_HTTP(LedgerService, TournamentChips, body)
{
  return ledger_service::answer(
    ledger::templates::tournaments::chips(ledger_service::meta(body->reason()),
                                          body->player().value(),
                                          body->tournament().value(),
                                          body->session().value(),
                                          ledger_service::signedFunds(*body->chips(), body->direction() == ledger_api::ChipDirection::Issue),
                                          body->idempotency_key().value()));
}
