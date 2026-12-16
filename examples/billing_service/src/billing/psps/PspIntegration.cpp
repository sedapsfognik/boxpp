#include "billing/psps/PspIntegration.hpp"

#include "billing/core/Failures.hpp"
#include "generated/cpp/enums/PspIdConversions.hpp"

namespace billing
{

boxpp::ServiceResult<DepositStarted> PspIntegration::requestDeposit(const DepositContext& /*context*/) noexcept
{
  return boxpp::ServiceResult<DepositStarted>::fail(badRequest(billing_api::DepositErrorCode::NotSupportedPaymentProvider,
                                                               "incorrect deposit payment provider id: " + std::to_string(static_cast<std::int32_t>(psp()))));
}

boxpp::ServiceResult<PspAnswer> PspIntegration::requestWithdrawal(BillingTx& /*tx*/, const WithdrawalContext& /*context*/) noexcept
{
  return boxpp::ServiceResult<PspAnswer>::fail(internal("no such payment provider [" + billing_api::toStringStd(psp()) + "] available for withdrawals"));
}

boxpp::ServiceResult<PspAnswer>
PspIntegration::approveDepositByPrm(BillingTx& /*tx*/, const boxpp::Uuid& /*transactionUuid*/, const std::string& /*comment*/) noexcept
{
  return boxpp::ServiceResult<PspAnswer>::fail(badRequest("deposit approval is not supported for " + billing_api::toStringStd(psp())));
}

boxpp::ServiceResult<PspAnswer> PspIntegration::approveWithdrawalByPrm(BillingTx& /*tx*/, const WithdrawalContext& /*context*/) noexcept
{
  return boxpp::ServiceResult<PspAnswer>::fail(internal("no such payment provider [" + billing_api::toStringStd(psp()) + "] available for withdrawals"));
}

std::optional<boxpp::Failure> PspIntegration::receiveDepositWebhook(const boxpp::HttpRequest& request) noexcept
{
  if (const std::optional<boxpp::Failure> refused = checkDepositSignature(request))
  {
    return refused;
  }

  return depositWebhook(request);
}

std::optional<boxpp::Failure> PspIntegration::receiveWithdrawalWebhook(const boxpp::HttpRequest& request) noexcept
{
  if (const std::optional<boxpp::Failure> refused = checkWithdrawalSignature(request))
  {
    return refused;
  }

  return withdrawalWebhook(request);
}

std::optional<boxpp::Failure> PspIntegration::checkDepositSignature(const boxpp::HttpRequest& /*request*/) const noexcept
{
  return std::nullopt;
}

std::optional<boxpp::Failure> PspIntegration::checkWithdrawalSignature(const boxpp::HttpRequest& /*request*/) const noexcept
{
  return std::nullopt;
}

std::optional<boxpp::Failure> PspIntegration::depositWebhook(const boxpp::HttpRequest& /*request*/) noexcept
{
  return notFound(billing_api::toStringStd(psp()) + " has no deposit webhook");
}

std::optional<boxpp::Failure> PspIntegration::withdrawalWebhook(const boxpp::HttpRequest& /*request*/) noexcept
{
  return notFound(billing_api::toStringStd(psp()) + " has no withdrawal webhook");
}

} // namespace billing
