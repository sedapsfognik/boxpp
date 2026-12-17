#include "billing/accounts/PaymentAccountList.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<PaymentAccounts> BillingService::paymentAccounts(const billing_api::PlayerId& player) noexcept
{
  return answered(billing::accounts::paymentAccounts(*this, player), as503);
}
