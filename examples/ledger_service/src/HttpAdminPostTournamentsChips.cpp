#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsChips.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournaments/chips on the `admin` server - give tournament chips (positive) or take them back (negative).
// Chips: tournament_chip_issuer(t) ↔ player_in_play(session).

BOXPP_HTTP(LedgerService, TournamentChips, body)
{
  return ledger_service::answer(ledger::templates::tournaments::chips(ledger_service::meta(body->reason()),
                                                                      body->player().value(),
                                                                      body->tournament().value(),
                                                                      body->session().value(),
                                                                      ledger_service::fundsOf(*body->chips()),
                                                                      body->idempotency_key().value()));
}
