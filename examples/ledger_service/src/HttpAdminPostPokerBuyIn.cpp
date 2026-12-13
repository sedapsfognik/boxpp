#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerBuyIn.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/buy_in on the `admin` server - PokerBoughtIn: chips onto a table, from available or (with an entry) from a waitlist entry.
// BuyIn, Rebuy, AutoRebuy: available or the entry → player_in_play(table); seating closes the entry.

namespace
{
Receipt post(const PokerBoughtIn& body) noexcept
{
  const auto meta = ledger_service::meta(body.reason());
  if (const auto& entry = body.waitlist_entry_id())
  {
    const ledger::templates::poker::SeatArgs seat{
      .player         = body.player_id().value(),
      .funds          = ledger_service::fundsOf(*body.funds()),
      .entryId        = entry->value(),
      .tableId        = body.table_id().value(),
      .idempotencyKey = body.idempotency_key().value(),
    };
    return ledger_service::answer(ledger_service::engine().post(ledger::templates::poker::boughtIn(meta, seat)));
  }
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::poker::boughtIn(
    meta, body.player_id().value(), body.table_id().value(), ledger_service::fundsOf(*body.funds()), body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerBoughtIn, items)
{
  return ledger_service::each<Result>(items, post);
}
