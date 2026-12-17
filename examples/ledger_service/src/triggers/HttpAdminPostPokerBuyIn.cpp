#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerBuyIn.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /poker/buy_in on the `admin` server - PokerBoughtIn: chips onto a table, from available or (with an entry) from a waitlist entry.
// BuyIn, Rebuy, AutoRebuy: available or the entry → player_in_play(table); seating closes the entry.

BOXPP_HTTP(LedgerService, LedgerService& service, PokerBoughtIn items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::pokerBoughtIn));
}
