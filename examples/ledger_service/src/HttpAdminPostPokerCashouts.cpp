#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerCashouts.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/poker.h"

// POST /poker/cashouts on the `admin` server - chips off a table: the table → available.
// Cashout and LogicErrorRestore: player_in_play(table) → available.

// clang-format off
BOXPP_HTTP(LedgerService, PokerCashout, body)
// clang-format on
{
  const auto meta = ledger_service::meta(body->reason());
  const auto unit = ledger_service::unitOf(body->currency(), body->money_type());
  if (const auto amount = body->amount())
    return ledger_service::answer(ledger_service::engine().post(
      ledger::templates::poker::cashoutAmount(meta, body->player().value(), unit, body->table().value(), amount->value(), body->idempotency_key().value())));
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::poker::cashout(meta, body->player().value(), unit, body->table().value(), body->idempotency_key().value())));
}
