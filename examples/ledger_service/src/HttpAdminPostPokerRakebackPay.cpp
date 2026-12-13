#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRakebackPay.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/rakeback/pay on the `admin` server - rakeback: the house's rakeback expense → the player.
// Rakeback: house_rakeback_expense → available or player_in_play(table).

namespace
{
Receipt post(const PokerRakebackPaid& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::poker::rakebackPaid(ledger_service::meta(ledger_api::UpdateBalanceReason::Rakeback),
                                                                         body.player_id().value(),
                                                                         ledger_service::fundsOf(*body.funds()),
                                                                         body.idempotency_key().value(),
                                                                         ledger_service::textOf(body.table_id()))));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerRakebackPaid, items)
{
  return ledger_service::each<Result>(items, post);
}
