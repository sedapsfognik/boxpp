#include "psps/fourbill/FourBillMercadoPagoIntegration.hpp"

#include "logic/core/ServiceErrors.hpp"
#include "psps/fourbill/FourBillDeposits.hpp"
#include "psps/fourbill/FourBillPayouts.hpp"
#include "psps/fourbill/FourBillRouting.hpp"

namespace billing::psps::fourbill
{

FourBillMercadoPagoIntegration::FourBillMercadoPagoIntegration(BillingService& billing) noexcept
  : FourBillIntegration(billing)
  , billing_(billing)
  , gateway_(getGateway(billing, billing_api::PspId::FourBillMercadoPago))
{
}

billing_api::PspId FourBillMercadoPagoIntegration::getPsp() const noexcept
{
  return billing_api::PspId::FourBillMercadoPago;
}

boxpp::ServiceResult<DepositStarted> FourBillMercadoPagoIntegration::requestDeposit(const DepositContext& context) noexcept
{
  if (!gateway_)
  {
    return boxpp::ServiceResult<DepositStarted>::ofError(
      internal(billing_api::DepositErrorCode::DepositPreparationFailed, "4bill has no settings (psps.fourbill)"));
  }

  return fourbill::requestDeposit(billing_, *gateway_, context);
}

boxpp::ServiceResult<PspAnswer> FourBillMercadoPagoIntegration::requestWithdrawal(BillingTx& tx, const WithdrawalContext& context) noexcept
{
  if (!gateway_)
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(internal("4bill has no settings (psps.fourbill)"));
  }

  return requestPayout(billing_, *gateway_, tx, context);
}

} // namespace billing::psps::fourbill
