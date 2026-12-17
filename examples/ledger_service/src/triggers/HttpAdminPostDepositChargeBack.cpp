#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositChargeBack.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /deposit/charge_back on the `admin` server: DepositChargedBack. The payer reversed a deposit:
// what the player still has goes back to the provider, the rest becomes the player's debt.

BOXPP_HTTP(LedgerService, LedgerService& service, DepositChargedBack items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::depositChargedBack));
}
