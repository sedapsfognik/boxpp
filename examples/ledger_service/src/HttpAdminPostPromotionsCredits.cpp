#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPromotionsCredits.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /promotions/credits on the `admin` server - a promotional credit: the campaign's expense → the player.
// Every promotional credit: house_bonus_expense(campaign) → available or player_in_play(table).

// clang-format off
BOXPP_HTTP(LedgerService, PromoCredit, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::promo::credit(ledger_service::meta(body->reason()), body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()),
      body->campaign().value(), body->amount().value(), body->idempotency_key().value(), body->table())));
}
