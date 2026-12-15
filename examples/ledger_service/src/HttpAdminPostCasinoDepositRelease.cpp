#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoDepositRelease.hpp"

#include "LedgerService.hpp"

// POST /casino/deposit/release on the `admin` server - release a deposit reservation no bonus took.
// CasinoDepositReleased: player_bonus_deposit(deposit) → available, closed.

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoDepositReleased items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::casinoDepositReleased));
}
