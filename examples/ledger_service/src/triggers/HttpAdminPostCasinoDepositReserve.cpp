#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositReserve.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /casino/deposit/reserve on the `admin` server - reserve a qualifying deposit for a casino bonus.
// CasinoDepositReserved: available → player_bonus_deposit(deposit).

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoDepositReserved items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::casinoDepositReserved));
}
