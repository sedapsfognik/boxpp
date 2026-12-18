#include "logic/withdrawals/Transitions.hpp"

#include "generated/cpp/enums/TransactionTypeConversions.hpp"
#include "logic/core/ServiceErrors.hpp"
#include "logic/withdrawals/TerminalResponse.hpp"

namespace billing::withdrawals
{

namespace
{

std::string getTypeNumber(billing_api::TransactionType type) noexcept
{
  return std::to_string(billing_api::toInt(type));
}

/// The previous row's type as today's text names it: 0 (today's Invalid) when there is none.
std::string getPreviousNumber(const std::optional<billing_api::TransactionType>& previous) noexcept
{
  return previous ? getTypeNumber(*previous) : std::string("0");
}

} // namespace

bool isPrmFinalApprovalAllowedFromPrevious(billing_api::TransactionType previous, const std::optional<std::string>& latestResponse) noexcept
{
  // One lane: a terminal Risk Manager decision is a PRM decision, so any PRM outcome may act on the
  // player's request directly.
  if (previous == billing_api::TransactionType::WithdrawalRequestedByPlayer)
  {
    return true;
  }

  // Legacy safety: a withdrawal recorded as *ByRiskManager by the earlier hotfix is not driven again.
  if (previous == billing_api::TransactionType::WithdrawalApprovedByRiskManager)
  {
    return false;
  }

  // TODO(billing): a failed conversion (18/19) and a non-terminal legacy reject/cancel (67/68) already
  // returned (or withheld) the pending money, yet a PRM cancel may follow and return it again, or an
  // approval pay out money no longer held (bug B4); kept. Today: WithdrawalAPI.cpp:317-327.
  if (previous == billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed ||
      previous == billing_api::TransactionType::WithdrawalConversionFromPaymentProviderCurrencyFailed)
  {
    return true;
  }

  if (previous == billing_api::TransactionType::WithdrawalRejectedByRiskManager || previous == billing_api::TransactionType::WithdrawalCancelledByRiskManager)
  {
    return !isTerminalRiskResponse(latestResponse);
  }

  return false;
}

boxpp::ServiceResult<bool> isTransitionAllowed(billing_api::TransactionType newType,
                                               const std::optional<billing_api::TransactionType>& previous,
                                               const std::optional<std::string>& latestResponse) noexcept
{
  switch (newType)
  {
    // deposit
    case billing_api::TransactionType::DepositRequestedByPlayer:
    case billing_api::TransactionType::DepositRequestedByPlayerFailed:
      return boxpp::ServiceResult<bool>::of(true);
    case billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider:
    case billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed:
      return boxpp::ServiceResult<bool>::of(previous == billing_api::TransactionType::DepositRequestedByPlayer);
    case billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider:
    case billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider:
    case billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider:
      return boxpp::ServiceResult<bool>::of(previous == billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider ||
                                            previous == billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider);

    // withdrawal
    case billing_api::TransactionType::WithdrawalRequestedByPlayer:
    case billing_api::TransactionType::WithdrawalRequestedByPlayerFailed:
      return boxpp::ServiceResult<bool>::of(true);
    case billing_api::TransactionType::WithdrawalApprovedByRiskManager:
    case billing_api::TransactionType::WithdrawalRejectedByRiskManager:
    case billing_api::TransactionType::WithdrawalCancelledByRiskManager:
      return boxpp::ServiceResult<bool>::of(previous == billing_api::TransactionType::WithdrawalRequestedByPlayer);
    case billing_api::TransactionType::WithdrawalApprovedByPrm:
    case billing_api::TransactionType::WithdrawalDeclinedByPrm:
    case billing_api::TransactionType::WithdrawalCancelledByPrm:
      return boxpp::ServiceResult<bool>::of(previous.has_value() && isPrmFinalApprovalAllowedFromPrevious(*previous, latestResponse));
    case billing_api::TransactionType::WithdrawalCancelledByPlayer:
      return boxpp::ServiceResult<bool>::of(previous == billing_api::TransactionType::WithdrawalRequestedByPlayer);
    case billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalRequestDeclinedByPaymentProvider:
      return boxpp::ServiceResult<bool>::of(previous == billing_api::TransactionType::WithdrawalApprovedByPrm ||
                                            previous == billing_api::TransactionType::WithdrawalApprovedByRiskManager);
    case billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalRequestApprovalPeriodExpired:
      return boxpp::ServiceResult<bool>::of(previous == billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider ||
                                            previous == billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider);

    default:
      // TODO(billing): WithdrawalWebhookExpiredByPaymentProvider (55) and the conversion failures (18/19)
      // have no rule, so asking for them refuses (bug B24); kept. Today: WithdrawalAPI.cpp:2943-2948.
      return boxpp::ServiceResult<bool>::ofError(
        badRequest(billing_api::DepositErrorCode::IncorrectNewTransactionTypeId, "incorrect new transaction type id: " + getTypeNumber(newType)));
  }
}

std::optional<boxpp::ServiceError> checkTransition(billing_api::TransactionType newType, const std::optional<PaymentTransactionData>& latest) noexcept
{
  const std::optional<billing_api::TransactionType> previous = latest ? std::optional<billing_api::TransactionType>(latest->type_id()) : std::nullopt;

  const std::optional<std::string> response =
    latest && latest->psp_response() ? std::optional<std::string>(std::string(latest->psp_response()->value())) : std::nullopt;

  const boxpp::ServiceResult<bool> allowed = isTransitionAllowed(newType, previous, response);
  if (!allowed.ok())
  {
    return allowed.error;
  }

  if (!*allowed.value)
  {
    return badRequest(billing_api::DepositErrorCode::IncorrectPreviousTransactionTypeId,
                      "inappropriate previous transaction type state id: " + getPreviousNumber(previous));
  }

  return std::nullopt;
}

} // namespace billing::withdrawals
