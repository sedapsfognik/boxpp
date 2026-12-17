#include "billing/withdrawals/CancelByPlayer.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<void> BillingService::cancelWithdrawalByPlayer(const billing_api::PlayerId& player, const WithdrawalCancelByPlayer& request) noexcept
{
  return answered(billing::withdrawals::cancelWithdrawalByPlayer(*this, player, request), as400Or503);
}
