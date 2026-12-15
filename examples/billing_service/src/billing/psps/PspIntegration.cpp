#include "billing/psps/PspIntegration.hpp"

#include "billing/core/Failures.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"

namespace billing
{

Outcome<DepositStarted> PspIntegration::requestDeposit(const DepositContext& /*context*/) noexcept
{
  return Outcome<DepositStarted>::fail(badRequest(billing_api::DepositErrorCode::NotSupportedPaymentProvider,
                                                  "incorrect deposit payment provider id: " + std::to_string(static_cast<std::int32_t>(psp()))));
}

Outcome<PspAnswer> PspIntegration::requestWithdrawal(BillingTx& /*tx*/, const WithdrawalContext& /*context*/) noexcept
{
  return Outcome<PspAnswer>::fail(internal("no such payment provider [" + billing_api::toStringStd(psp()) + "] available for withdrawals"));
}

Outcome<PspAnswer> PspIntegration::approveDepositByPrm(BillingTx& /*tx*/, const boxpp::Uuid& /*transactionUuid*/, const std::string& /*comment*/) noexcept
{
  return Outcome<PspAnswer>::fail(badRequest("deposit approval is not supported for " + billing_api::toStringStd(psp())));
}

Outcome<PspAnswer> PspIntegration::approveWithdrawalByPrm(BillingTx& /*tx*/, const WithdrawalContext& /*context*/) noexcept
{
  return Outcome<PspAnswer>::fail(internal("no such payment provider [" + billing_api::toStringStd(psp()) + "] available for withdrawals"));
}

} // namespace billing
