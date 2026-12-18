#include "psps/fourbill/FourBillIntegration.hpp"

#include "generated/cpp/models/requests/TransactionPathValidator.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "psps/fourbill/FourBillDepositWebhook.hpp"
#include "psps/fourbill/FourBillWithdrawalWebhook.hpp"

#include <string>

#include <boxpp/adapters/http/UrlParamsReader.hpp>
#include <boxpp/service/ResultMacros.hpp>
#include <boxpp/service/ServiceResult.hpp>
#include <boxpp/types/Uuid.hpp>

namespace billing::psps::fourbill
{

namespace
{

/// The uuid of the request's path, read as boxpp read it before the handler took only the request:
/// TransactionPath from the path matched against `pathPattern`, its failure the same 400 text.
boxpp::ServiceResult<boxpp::Uuid> getTransactionUuid(const boxpp::HttpRequest& request, const std::string& pathPattern) noexcept
{
  boxpp::UrlParamsReader reader(pathPattern, request.path(), request.queryString());
  const boxpp::CreateResult<TransactionPath> path = TransactionPathValidator::read(reader);
  if (!path.model)
  {
    return boxpp::ServiceResult<boxpp::Uuid>::ofError(badRequest("Query validation error: " + path.error.value_or("not valid")));
  }

  return boxpp::ServiceResult<boxpp::Uuid>::of(path.model->transactionUuid());
}

} // namespace

FourBillIntegration::FourBillIntegration(BillingService& billing) noexcept : billing_(billing)
{
}

std::optional<boxpp::ServiceError> FourBillIntegration::depositWebhook(const boxpp::HttpRequest& request) noexcept
{
  const auto transactionUuid = TRY(getTransactionUuid(request, "/fourbill/deposit_webhook/{transaction_uuid}"));

  return recordDepositStatus(billing_, transactionUuid);
}

std::optional<boxpp::ServiceError> FourBillIntegration::withdrawalWebhook(const boxpp::HttpRequest& request) noexcept
{
  const auto transactionUuid = TRY(getTransactionUuid(request, "/fourbill/withdrawal_webhook/{transaction_uuid}"));

  return recordPayoutStatus(billing_, transactionUuid);
}

} // namespace billing::psps::fourbill
