#include "billing/withdrawals/WithdrawalHintsFlow.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<WithdrawalHints> BillingService::withdrawalHints(const billing_api::PlayerId& player, const WithdrawalHintsRequest& request) noexcept
{
  return answered(billing::withdrawals::withdrawalHints(*this, player, request), as400Or503);
}
