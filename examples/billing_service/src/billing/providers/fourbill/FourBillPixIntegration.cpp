#include "billing/providers/fourbill/FourBillPixIntegration.hpp"

#include "billing/core/Failures.hpp"
#include "billing/providers/fourbill/FourBillDeposits.hpp"
#include "billing/providers/fourbill/FourBillPayouts.hpp"
#include "billing/providers/fourbill/FourBillRouting.hpp"

namespace billing::providers::fourbill
{

FourBillPixIntegration::FourBillPixIntegration(billing::Billing& billing) noexcept
  : billing_(billing)
  , gateway_(gatewayOf(billing, billing_api::PspId::FourBillPix))
{
}

billing_api::PspId FourBillPixIntegration::provider() const noexcept
{
  return billing_api::PspId::FourBillPix;
}

Outcome<DepositStarted> FourBillPixIntegration::requestDeposit(const DepositContext& context) noexcept
{
  if (!gateway_)
  {
    return Outcome<DepositStarted>::fail(internal(billing_api::DepositErrorCode::DepositPreparationFailed, "4bill has no settings (providers.fourbill)"));
  }
  return fourbill::requestDeposit(billing_, *gateway_, context);
}

Outcome<ProviderAnswer> FourBillPixIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  if (!gateway_)
  {
    return Outcome<ProviderAnswer>::fail(internal("4bill has no settings (providers.fourbill)"));
  }
  return requestPayout(billing_, *gateway_, tx, context);
}

} // namespace billing::providers::fourbill
