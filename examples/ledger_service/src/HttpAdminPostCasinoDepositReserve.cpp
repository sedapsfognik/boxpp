#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositReserve.hpp"

#include "LedgerService.hpp"

// POST /casino/deposit/reserve on the `admin` server - reserve a qualifying deposit for a casino bonus.
// CasinoDepositReserved: available → player_bonus_deposit(deposit).

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoDepositReserved items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::casinoDepositReserved));
}
