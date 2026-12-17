#include "billing/withdrawals/RequestWithdrawalLegacy.hpp"

#include "service/BillingService.hpp"

boxpp::ServiceResult<WithdrawalsStarted> BillingService::requestWithdrawalLegacy(const billing_api::PlayerId& player,
                                                                                 const WithdrawalRequestV1& request) noexcept
{
  return answered(billing::withdrawals::requestWithdrawalLegacy(*this, player, request), as400Or503);
}
