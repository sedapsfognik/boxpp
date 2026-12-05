#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsChips.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /tournaments/chips on the `admin` server - issue or burn tournament chips.
// Chips: tournament_chip_issuer(t) ↔ player_in_play(session).

// clang-format off
BOXPP_HTTP(LedgerService, TournamentChips, body)
// clang-format on
{
  const ledger::Amount chips = body->direction() == ledger_api::ChipDirection::Issue ? body->chips().value() : -body->chips().value();
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::tournaments::chips(
    ledger_service::meta(body->reason()), body->player().value(), ledger_service::chipsOf(body->currency()), body->tournament().value(), body->session().value(), chips, body->idempotency_key().value())));
}
