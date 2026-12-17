#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoWinPay.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /casino/win/pay on the `admin` server - a casino win or refund: the aggregator → the player.
// CasinoWin and CasinoRefund: casino_aggregator_clearing → available (or a bonus's held winnings).

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoWinPaid items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::casinoWinPaid));
}
