#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerCashOut.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /poker/cash_out on the `admin` server - chips off a table: the table → available.
// Cashout and LogicErrorRestore: player_in_play(table) → available.

BOXPP_HTTP(LedgerService, LedgerService& service, PokerCashedOut items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::pokerCashedOut));
}
