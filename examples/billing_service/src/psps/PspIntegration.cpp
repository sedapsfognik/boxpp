#include "psps/PspIntegration.hpp"

#include "generated/cpp/enums/PspIdConversions.hpp"
#include "logic/core/ServiceErrors.hpp"

namespace billing
{

PspIntegration* PspIntegration::find(const PspIntegrations& integrations, const billing_api::PspId psp) noexcept
{
  const auto found = integrations.find(psp);
  return found == integrations.end() ? nullptr : found->second.get();
}

boxpp::ServiceResult<DepositStarted> PspIntegration::requestDeposit(const DepositContext& /*context*/) noexcept
{
  return boxpp::ServiceResult<DepositStarted>::ofError(
    badRequest(billing_api::DepositErrorCode::NotSupportedPaymentProvider,
               "incorrect deposit payment provider id: " + std::to_string(static_cast<std::int32_t>(getPsp()))));
}

boxpp::ServiceResult<PspAnswer> PspIntegration::requestWithdrawal(BillingTx& /*tx*/, const WithdrawalContext& /*context*/) noexcept
{
  return boxpp::ServiceResult<PspAnswer>::ofError(internal("no such payment provider [" + billing_api::toStringStd(getPsp()) + "] available for withdrawals"));
}

boxpp::ServiceResult<PspAnswer>
PspIntegration::approveDepositByPrm(BillingTx& /*tx*/, const boxpp::Uuid& /*transactionUuid*/, const std::string& /*comment*/) noexcept
{
  return boxpp::ServiceResult<PspAnswer>::ofError(badRequest("deposit approval is not supported for " + billing_api::toStringStd(getPsp())));
}

boxpp::ServiceResult<PspAnswer> PspIntegration::approveWithdrawalByPrm(BillingTx& /*tx*/, const WithdrawalContext& /*context*/) noexcept
{
  return boxpp::ServiceResult<PspAnswer>::ofError(internal("no such payment provider [" + billing_api::toStringStd(getPsp()) + "] available for withdrawals"));
}

std::optional<boxpp::ServiceError> PspIntegration::receiveDepositWebhook(const boxpp::HttpRequest& request) noexcept
{
  if (const std::optional<boxpp::ServiceError> refused = checkDepositSignature(request))
  {
    return refused;
  }

  return depositWebhook(request);
}

std::optional<boxpp::ServiceError> PspIntegration::receiveWithdrawalWebhook(const boxpp::HttpRequest& request) noexcept
{
  if (const std::optional<boxpp::ServiceError> refused = checkWithdrawalSignature(request))
  {
    return refused;
  }

  return withdrawalWebhook(request);
}

std::optional<boxpp::ServiceError> PspIntegration::checkDepositSignature(const boxpp::HttpRequest& /*request*/) const noexcept
{
  return std::nullopt;
}

std::optional<boxpp::ServiceError> PspIntegration::checkWithdrawalSignature(const boxpp::HttpRequest& /*request*/) const noexcept
{
  return std::nullopt;
}

std::optional<boxpp::ServiceError> PspIntegration::depositWebhook(const boxpp::HttpRequest& /*request*/) noexcept
{
  return notFound(billing_api::toStringStd(getPsp()) + " has no deposit webhook");
}

std::optional<boxpp::ServiceError> PspIntegration::withdrawalWebhook(const boxpp::HttpRequest& /*request*/) noexcept
{
  return notFound(billing_api::toStringStd(getPsp()) + " has no withdrawal webhook");
}

} // namespace billing
