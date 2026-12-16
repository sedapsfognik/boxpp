#include "billing/psps/payplace/PayplaceAppleGooglePayIntegration.hpp"

namespace billing::psps::payplace
{

PayplaceAppleGooglePayIntegration::PayplaceAppleGooglePayIntegration(BillingService& billing) noexcept
  : PayplaceIntegration(billing)
  , gateway_(billing, billing_api::PspId::PayplaceAppleGooglePay)
{
}

billing_api::PspId PayplaceAppleGooglePayIntegration::psp() const noexcept
{
  return billing_api::PspId::PayplaceAppleGooglePay;
}

boxpp::ServiceResult<DepositStarted> PayplaceAppleGooglePayIntegration::requestDeposit(const DepositContext& context) noexcept
{
  return gateway_.requestDeposit(context);
}

} // namespace billing::psps::payplace
