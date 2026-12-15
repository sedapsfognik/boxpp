#include "billing/psps/payplace/PayplaceAppleGooglePayIntegration.hpp"

namespace billing::psps::payplace
{

PayplaceAppleGooglePayIntegration::PayplaceAppleGooglePayIntegration(billing::Billing& billing) noexcept
  : PayplaceIntegration(billing)
  , gateway_(billing, billing_api::PspId::PayplaceAppleGooglePay)
{
}

billing_api::PspId PayplaceAppleGooglePayIntegration::psp() const noexcept
{
  return billing_api::PspId::PayplaceAppleGooglePay;
}

Outcome<DepositStarted> PayplaceAppleGooglePayIntegration::requestDeposit(const DepositContext& context) noexcept
{
  return gateway_.requestDeposit(context);
}

} // namespace billing::psps::payplace
