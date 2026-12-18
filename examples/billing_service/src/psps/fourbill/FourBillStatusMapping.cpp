#include "psps/fourbill/FourBillStatusMapping.hpp"

#include "generated/cpp/enums/FourBillStatusConversions.hpp"
#include "logic/core/ServiceErrors.hpp"

#include <limits>
#include <string>

#include <boxpp/EnumConversions.hpp>

#include <string_view>

namespace billing::psps::fourbill
{

namespace
{

// Today's texts (Pix.cpp:476-482). TODO(billing): the second one ends with "Received status code: " and no
// code: the code went into the exception's data, which the handler drops (bugs 19, 23); kept.
constexpr std::string_view invalidStatusText   = "Failed to determine payment status - payment status is invalid or empty.";
constexpr std::string_view unhandledStatusText = "Failed to determine payment status. Received status code: ";

} // namespace

std::optional<billing_api::FourBillStatus> getStatusOf(std::int64_t code) noexcept
{
  if (code < 0 || code > std::numeric_limits<std::uint8_t>::max())
  {
    return std::nullopt;
  }

  return boxpp::fromInt<billing_api::FourBillStatus>(static_cast<std::uint8_t>(code));
}

boxpp::ServiceResult<billing_api::TransactionType> getDepositRowType(std::int64_t code) noexcept
{
  const std::optional<billing_api::FourBillStatus> statusOf = getStatusOf(code);
  if (!statusOf)
  {
    return boxpp::ServiceResult<billing_api::TransactionType>::ofError(
      badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, std::string(invalidStatusText)));
  }

  switch (*statusOf)
  {
    case billing_api::FourBillStatus::Success:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider);
    case billing_api::FourBillStatus::Failed:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositRequestedByPlayerFailed);
    case billing_api::FourBillStatus::Cancelled:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider);
    case billing_api::FourBillStatus::Pending:
      // Today's "TODO: better reason?" (ZP-4355): a pending payment is "awaiting fiat received".
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositWebhookAwaitFiatReceived);
    case billing_api::FourBillStatus::Expired:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositLinkExpired);
    case billing_api::FourBillStatus::New:
    case billing_api::FourBillStatus::Reversed:
    case billing_api::FourBillStatus::Authorized:
      break;
  }

  return boxpp::ServiceResult<billing_api::TransactionType>::ofError(
    badRequest(billing_api::DepositErrorCode::IncorrectDepositWebhookStatus, std::string(unhandledStatusText)));
}

boxpp::ServiceResult<billing_api::TransactionType> getWithdrawalRowType(std::int64_t code) noexcept
{
  const std::optional<billing_api::FourBillStatus> statusOf = getStatusOf(code);
  if (!statusOf)
  {
    return boxpp::ServiceResult<billing_api::TransactionType>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus, std::string(invalidStatusText)));
  }

  switch (*statusOf)
  {
    case billing_api::FourBillStatus::Success:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider);
    case billing_api::FourBillStatus::Failed:
    case billing_api::FourBillStatus::Cancelled:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider);
    case billing_api::FourBillStatus::Pending:
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider);
    case billing_api::FourBillStatus::Expired:
      // TODO(billing): an expired payout is recorded as a deposit's DepositLinkExpired with no balance effect
      // (bug 4): the money stays pending for good, no refund. Kept. Today: Pix.cpp:672-676, MP.cpp:703-707.
      return boxpp::ServiceResult<billing_api::TransactionType>::of(billing_api::TransactionType::DepositLinkExpired);
    case billing_api::FourBillStatus::New:
    case billing_api::FourBillStatus::Reversed:
    case billing_api::FourBillStatus::Authorized:
      break;
  }

  return boxpp::ServiceResult<billing_api::TransactionType>::ofError(
    badRequest(billing_api::WithdrawalErrorCode::IncorrectWithdrawalWebhookStatus, std::string(unhandledStatusText)));
}

} // namespace billing::psps::fourbill
