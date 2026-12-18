#include "psps/unityfinance/UnityFinanceStatuses.hpp"

#include "generated/cpp/enums/UnityFinanceApplePlatform.hpp"
#include "generated/cpp/enums/UnityFinanceApplePlatformConversions.hpp"
#include "generated/cpp/enums/UnityFinanceInvoiceStatusConversions.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <string>

namespace billing::psps::unityfinance
{

namespace
{

// boxpp's fromString also reads a value's own name ("Success"); today's spellings are the aliases only, so a
// value counts only when its spelling is the text.
std::optional<billing_api::UnityFinanceApplePlatform> getApplePlatform(std::string_view text) noexcept
{
  const std::optional<billing_api::UnityFinanceApplePlatform> platform = boxpp::fromString<billing_api::UnityFinanceApplePlatform>(text);
  return platform && billing_api::toStringStd(*platform) == text ? platform : std::nullopt;
}

} // namespace

std::optional<billing_api::UnityFinanceInvoiceStatus> getInvoiceStatus(std::string_view text) noexcept
{
  const std::optional<billing_api::UnityFinanceInvoiceStatus> status = boxpp::fromString<billing_api::UnityFinanceInvoiceStatus>(text);
  return status && billing_api::toStringStd(*status) == text ? status : std::nullopt;
}

boxpp::ServiceResult<billing_api::TransactionType> getDepositRowTypeOf(std::string_view status) noexcept
{
  const std::optional<billing_api::UnityFinanceInvoiceStatus> invoiceStatus = getInvoiceStatus(status);
  if (!invoiceStatus)
  {
    return boxpp::ServiceResult<billing_api::TransactionType>::ofError(
      badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "Failed to determine payment status - payment status is invalid or empty."));
  }

  switch (*invoiceStatus)
  {
    case billing_api::UnityFinanceInvoiceStatus::OnReview:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider);
    case billing_api::UnityFinanceInvoiceStatus::Blocked:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookDispute);
    case billing_api::UnityFinanceInvoiceStatus::Success:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider);
    case billing_api::UnityFinanceInvoiceStatus::Canceled:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider);
    case billing_api::UnityFinanceInvoiceStatus::WaitAccept:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookAwaitFiatSent);
    case billing_api::UnityFinanceInvoiceStatus::Process:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookAwaitFiatReceived);
    case billing_api::UnityFinanceInvoiceStatus::Expired:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositLinkExpired);
    case billing_api::UnityFinanceInvoiceStatus::New:
    case billing_api::UnityFinanceInvoiceStatus::Chargeback:
    case billing_api::UnityFinanceInvoiceStatus::Refunded:
    case billing_api::UnityFinanceInvoiceStatus::Chargebacked:
    case billing_api::UnityFinanceInvoiceStatus::Refund:
    case billing_api::UnityFinanceInvoiceStatus::PartialRefunded:
    case billing_api::UnityFinanceInvoiceStatus::Corrected:
      break;
  }

  // TODO(billing): today the received status is passed as the exception's data, which the handler drops
  // (bug 13): the text doesn't name it. Kept.
  return boxpp::ServiceResult<billing_api::TransactionType>::ofError(
    badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, "Failed to determine payment status. Received status: "));
}

billing_api::UnityFinancePaymentMethod getPaymentMethodOf(const std::optional<std::string>& platform) noexcept
{
  return platform && getApplePlatform(*platform) ? billing_api::UnityFinancePaymentMethod::ApplePay : billing_api::UnityFinancePaymentMethod::GooglePay;
}

} // namespace billing::psps::unityfinance
