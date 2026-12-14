#include "billing/providers/ProviderIntegration.hpp"

#include "billing/core/Failures.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"

namespace billing
{

Outcome<DepositStarted> ProviderIntegration::requestDeposit(const DepositContext& /*context*/) noexcept
{
  return Outcome<DepositStarted>::fail(badRequest(billing_api::DepositErrorCode::NotSupportedPaymentProvider,
                                                  "incorrect deposit payment provider id: " + std::to_string(static_cast<std::int32_t>(provider()))));
}

Outcome<ProviderAnswer> ProviderIntegration::requestWithdrawal(BillingTx& /*tx*/, const WithdrawalContext& /*context*/) noexcept
{
  return Outcome<ProviderAnswer>::fail(internal("no such payment provider [" + billing_api::toStringStd(provider()) + "] available for withdrawals"));
}

Outcome<ProviderAnswer>
ProviderIntegration::approveDepositByPrm(BillingTx& /*tx*/, const boxpp::Uuid& /*transactionUuid*/, const std::string& /*comment*/) noexcept
{
  return Outcome<ProviderAnswer>::fail(badRequest("deposit approval is not supported for " + billing_api::toStringStd(provider())));
}

Outcome<ProviderAnswer> ProviderIntegration::approveWithdrawalByPrm(BillingTx& /*tx*/, const WithdrawalContext& /*context*/) noexcept
{
  return Outcome<ProviderAnswer>::fail(internal("no such payment provider [" + billing_api::toStringStd(provider()) + "] available for withdrawals"));
}

} // namespace billing
