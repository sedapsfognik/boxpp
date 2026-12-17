#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRakebackPay.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /poker/rakeback/pay on the `admin` server - rakeback: the house's rakeback expense → the player.
// Rakeback: house_rakeback_expense → available or player_in_play(table).

BOXPP_HTTP(LedgerService, LedgerService& service, PokerRakebackPaid items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::pokerRakebackPaid));
}
