#include "billing/providers/payplace/PayplaceAppleGooglePayIntegration.hpp"

namespace billing::providers::payplace
{

PayplaceAppleGooglePayIntegration::PayplaceAppleGooglePayIntegration(billing::Billing& billing) noexcept
  : gateway_(billing, billing_api::PspId::PayplaceAppleGooglePay)
{
}

billing_api::PspId PayplaceAppleGooglePayIntegration::provider() const noexcept
{
  return billing_api::PspId::PayplaceAppleGooglePay;
}

Outcome<DepositStarted> PayplaceAppleGooglePayIntegration::requestDeposit(const DepositContext& context) noexcept
{
  return gateway_.requestDeposit(context);
}

} // namespace billing::providers::payplace
