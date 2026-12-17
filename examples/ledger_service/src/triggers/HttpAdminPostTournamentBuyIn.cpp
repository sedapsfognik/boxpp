#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentBuyIn.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /tournament/buy_in on the `admin` server - register, rebuy or add-on: buy-in → the pool, fee → the house, chips issued.
// BuyIn, Rebuy, AutoRebuy: the pool, the fee and the chips in one entry.

BOXPP_HTTP(LedgerService, LedgerService& service, TournamentBoughtIn items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::tournamentBoughtIn));
}
