#include "billing/psps/fourbill/FourBillMercadoPagoIntegration.hpp"

#include "billing/core/Failures.hpp"
#include "billing/psps/fourbill/FourBillDeposits.hpp"
#include "billing/psps/fourbill/FourBillPayouts.hpp"
#include "billing/psps/fourbill/FourBillRouting.hpp"

namespace billing::psps::fourbill
{

FourBillMercadoPagoIntegration::FourBillMercadoPagoIntegration(billing::Billing& billing) noexcept
  : FourBillIntegration(billing)
  , billing_(billing)
  , gateway_(gatewayOf(billing, billing_api::PspId::FourBillMercadoPago))
{
}

billing_api::PspId FourBillMercadoPagoIntegration::psp() const noexcept
{
  return billing_api::PspId::FourBillMercadoPago;
}

Outcome<DepositStarted> FourBillMercadoPagoIntegration::requestDeposit(const DepositContext& context) noexcept
{
  if (!gateway_)
  {
    return Outcome<DepositStarted>::fail(internal(billing_api::DepositErrorCode::DepositPreparationFailed, "4bill has no settings (psps.fourbill)"));
  }
  return fourbill::requestDeposit(billing_, *gateway_, context);
}

Outcome<PspAnswer> FourBillMercadoPagoIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  if (!gateway_)
  {
    return Outcome<PspAnswer>::fail(internal("4bill has no settings (psps.fourbill)"));
  }
  return requestPayout(billing_, *gateway_, tx, context);
}

} // namespace billing::psps::fourbill
