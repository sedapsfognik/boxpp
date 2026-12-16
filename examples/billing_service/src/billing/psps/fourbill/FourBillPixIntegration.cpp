#include "billing/psps/fourbill/FourBillPixIntegration.hpp"

#include "billing/core/ServiceErrors.hpp"
#include "billing/psps/fourbill/FourBillDeposits.hpp"
#include "billing/psps/fourbill/FourBillPayouts.hpp"
#include "billing/psps/fourbill/FourBillRouting.hpp"

namespace billing::psps::fourbill
{

FourBillPixIntegration::FourBillPixIntegration(BillingService& billing) noexcept
  : FourBillIntegration(billing)
  , billing_(billing)
  , gateway_(gatewayOf(billing, billing_api::PspId::FourBillPix))
{
}

billing_api::PspId FourBillPixIntegration::psp() const noexcept
{
  return billing_api::PspId::FourBillPix;
}

boxpp::ServiceResult<DepositStarted> FourBillPixIntegration::requestDeposit(const DepositContext& context) noexcept
{
  if (!gateway_)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "4bill has no settings (psps.fourbill)"));
  }

  return fourbill::requestDeposit(billing_, *gateway_, context);
}

boxpp::ServiceResult<PspAnswer> FourBillPixIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  if (!gateway_)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("4bill has no settings (psps.fourbill)"));
  }

  return requestPayout(billing_, *gateway_, tx, context);
}

} // namespace billing::psps::fourbill
