#include "billing/providers/fourbill/FourBillMercadoPagoIntegration.hpp"

#include "billing/core/Failures.hpp"
#include "billing/providers/fourbill/FourBillDeposits.hpp"
#include "billing/providers/fourbill/FourBillPayouts.hpp"
#include "billing/providers/fourbill/FourBillRouting.hpp"

namespace billing::providers::fourbill
{

FourBillMercadoPagoIntegration::FourBillMercadoPagoIntegration(billing::Billing& billing) noexcept
  : billing_(billing)
  , gateway_(gatewayOf(billing, billing_api::PspId::FourBillMercadoPago))
{
}

billing_api::PspId FourBillMercadoPagoIntegration::provider() const noexcept
{
  return billing_api::PspId::FourBillMercadoPago;
}

Outcome<DepositStarted> FourBillMercadoPagoIntegration::requestDeposit(const DepositContext& context) noexcept
{
  if (!gateway_)
  {
    return Outcome<DepositStarted>::fail(internal(billing_api::DepositErrorCode::DepositPreparationFailed, "4bill has no settings (providers.fourbill)"));
  }
  return fourbill::requestDeposit(billing_, *gateway_, context);
}

Outcome<ProviderAnswer> FourBillMercadoPagoIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  if (!gateway_)
  {
    return Outcome<ProviderAnswer>::fail(internal("4bill has no settings (providers.fourbill)"));
  }
  return requestPayout(billing_, *gateway_, tx, context);
}

} // namespace billing::providers::fourbill
