#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositChargeBack.hpp"

#include "LedgerService.hpp"

// POST /deposit/charge_back on the `admin` server: DepositChargedBack. The payer reversed a deposit:
// what the player still has goes back to the provider, the rest becomes the player's debt.

BOXPP_HTTP(LedgerService, LedgerService& service, DepositChargedBack items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::depositChargedBack));
}
