#include "billing/withdrawals/RiskReview.hpp"

#include "BillingService.hpp"
#include "billing/core/ExpectValid.hpp"
#include "billing/core/ServiceErrors.hpp"
#include "billing/storage/BillingTx.hpp"
#include "billing/withdrawals/ApproveWithdrawal.hpp"
#include "billing/withdrawals/CancelWithdrawal.hpp"
#include "billing/withdrawals/DeclineWithdrawal.hpp"
#include "billing/withdrawals/RealIpRule.hpp"
#include "billing/withdrawals/ReviewComments.hpp"
#include "billing/withdrawals/Transitions.hpp"
#include "generated/cpp/models/PspAnswerValidator.hpp"
#include "generated/cpp/models/withdrawals/ReviewCommentValidator.hpp"

#include <cstdint>
#include <optional>
#include <string>

#include <boxpp/service/storage/StorageResultAccess.hpp>

namespace billing::withdrawals
{

namespace
{

PspAnswer terminalAnswer() noexcept
{
  // TODO(billing): today the body is {"terminal":true} itself; the endpoint's PspAnswer carries it
  // as its `answer`. Today: WithdrawalAPI.cpp:1226, 1014.
  return expectValid(PspAnswerValidator::create(std::string(R"({"terminal":true})")), "PspAnswer");
}

ReviewComment noComment() noexcept
{
  return expectValid(ReviewCommentValidator::create({
                       .tg_manager_id = std::nullopt,
                       .text          = std::string(),
                       .canonical     = std::string(R"({"entries":[]})"),
                     }),
                     "ReviewComment");
}

// The locked latest row of the uuid, or 400 "transaction not found".
boxpp::ServiceResult<PaymentTransactionData> lockedLatest(BillingTx& tx, const boxpp::Uuid& uuid) noexcept
{
  const boxpp::StorageResult<std::optional<PaymentTransactionData>> latest = tx.latestRowLocked(uuid);
  if (!latest.ok())
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(latest));
  }

  if (!*latest.value)
  {
    return boxpp::ServiceResult<PaymentTransactionData>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
  }

  return boxpp::ServiceResult<PaymentTransactionData>::of(**latest.value);
}

boxpp::ServiceResult<PspAnswer> approve(const BillingService& billing, const WithdrawalRiskReview& request, const std::string& envelope) noexcept
{
  if (const std::optional<boxpp::ServiceError> noIp = checkRealIp(billing.settings(), request.customer_ip()))
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*noIp);
  }

  const boxpp::Uuid& uuid = request.withdrawal_request_uuid();
  // TODO(billing): review — changed from today: the original request and its stored data were checked
  // before the payment was locked and the transition checked; here after (only which 400 comes first
  // differs). Today: WithdrawalAPI.cpp:914-934.
  const boxpp::ServiceResult<PspAnswer> paid = billing.storage().write<PspAnswer>(
    [&billing, &request, &uuid, &envelope](BillingTx& tx) -> boxpp::ServiceResult<PspAnswer>
    {
      const boxpp::ServiceResult<PaymentTransactionData> latest = lockedLatest(tx, uuid);
      if (!latest.ok())
      {
        return boxpp::ServiceResult<PspAnswer>::ofError(*latest.error);
      }

      return approveLocked(tx, billing, *latest.value, envelope, request.fail_funds_conversion(), request.fail_withdrawal_preparation());
    });

  return paid;
}

boxpp::ServiceResult<PspAnswer> reject(const BillingService& billing, const boxpp::Uuid& uuid, const std::string& envelope) noexcept
{
  const boxpp::ServiceResult<PaymentTransactionData> declined = billing.storage().write<PaymentTransactionData>(
    [&billing, &uuid, &envelope](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> latest = lockedLatest(tx, uuid);
      if (!latest.ok())
      {
        return latest;
      }

      if (const std::optional<boxpp::ServiceError> refused = checkTransition(billing_api::TransactionType::WithdrawalDeclinedByPrm, *latest.value))
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(*refused);
      }

      return recordDecline(tx, billing.settings(), *latest.value, billing_api::UpdateBalanceReason::WithdrawalDeclineByPrm, envelope);
    });

  if (!declined.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*declined.error);
  }

  // TODO(account_service): today the reject e-mails the player (template WithdrawalDecline, the comment's
  // text as `comment`); account_service must send it on the WithdrawalDeclinedByPrm row's event. Today:
  // WithdrawalAPI.cpp:1233, 3017-3043.
  return boxpp::ServiceResult<PspAnswer>::of(terminalAnswer());
}

boxpp::ServiceResult<PspAnswer> cancel(const BillingService& billing, const boxpp::Uuid& uuid, const std::string& envelope) noexcept
{
  const boxpp::ServiceResult<PaymentTransactionData> cancelled = billing.storage().write<PaymentTransactionData>(
    [&billing, &uuid, &envelope](BillingTx& tx) -> boxpp::ServiceResult<PaymentTransactionData>
    {
      const boxpp::ServiceResult<PaymentTransactionData> latest = lockedLatest(tx, uuid);
      if (!latest.ok())
      {
        return latest;
      }

      const boxpp::StorageResult<std::optional<PaymentTransactionData>> original =
        tx.firstRowOfType(uuid, billing_api::TransactionType::WithdrawalRequestedByPlayer);
      if (!original.ok())
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(boxpp::errorOf(original));
      }

      if (!*original.value)
      {
        return boxpp::ServiceResult<PaymentTransactionData>::ofError(
          badRequest(billing_api::WithdrawalErrorCode::NoRequestedTransactionsToApproveWithdrawalByPrm, "transaction not found"));
      }

      return cancelWithdrawal(tx,
                              billing.settings(),
                              (*original.value)->id(),
                              billing_api::TransactionType::WithdrawalCancelledByPrm,
                              billing_api::UpdateBalanceReason::WithdrawalCancelByPrm,
                              envelope);
    });

  if (!cancelled.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*cancelled.error);
  }

  return boxpp::ServiceResult<PspAnswer>::of(terminalAnswer());
}

} // namespace

boxpp::ServiceResult<PspAnswer> reviewWithdrawal(const BillingService& billing, const WithdrawalRiskReview& request) noexcept
{
  // TODO(billing): today a missing action answered 400 WithdrawalInsufficientData "missing risk manager
  // action", an unknown one "invalid risk manager action", a numeric actor_tg_id a 500 (bug B14) and a
  // missing uuid 400 WithdrawalNoTransactionUuid; here boxpp refuses such a body (400, no code). Today:
  // WithdrawalAPI.cpp:75-86, 835, 869-873.
  const billing_api::RiskManagerReviewAction action = request.action();
  const std::string operation                       = reviewOperation(action);

  const std::optional<std::uint64_t> actorOfText = request.actor_tg_id() ? actorTgIdOfText(*request.actor_tg_id()) : std::nullopt;
  const std::optional<std::uint64_t> actorOfBody = actorOfText ? actorOfText : request.reviewed_by() ? tgManagerIdOfJson(*request.reviewed_by()) : std::nullopt;
  const std::optional<std::string>& commentJson  = request.comment_object() ? request.comment_object() : request.comment();
  const boxpp::ServiceResult<std::optional<ReviewComment>> parsed =
    commentJson ? parseManagerComment(*commentJson, operation) : boxpp::ServiceResult<std::optional<ReviewComment>>::of(std::nullopt);
  if (!parsed.ok())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(*parsed.error);
  }

  // The comment's manager stands in for an actor the body doesn't name.
  const std::optional<std::uint64_t> actorTgId = actorOfBody ? actorOfBody : *parsed.value ? (*parsed.value)->tg_manager_id() : std::nullopt;
  const ReviewComment comment                  = *parsed.value ? **parsed.value : noComment();
  if (reviewNeedsComment(action) && comment.text().empty())
  {
    return boxpp::ServiceResult<PspAnswer>::ofError(
      badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "comment is required for risk manager reject/cancel"));
  }

  const std::string envelope = reviewEnvelope(action, comment, actorTgId);

  // Today's single lane (WithdrawalAPI.cpp:262-283): APPROVED is WithdrawalApprovedByPrm, REJECTED
  // WithdrawalDeclinedByPrm, CANCELLED WithdrawalCancelledByPrm; the *ByRiskManager types are never written.
  switch (action)
  {
    case billing_api::RiskManagerReviewAction::Approved:
      return approve(billing, request, envelope);
    case billing_api::RiskManagerReviewAction::Rejected:
      return reject(billing, request.withdrawal_request_uuid(), envelope);
    case billing_api::RiskManagerReviewAction::Cancelled:
      return cancel(billing, request.withdrawal_request_uuid(), envelope);
  }

  return boxpp::ServiceResult<PspAnswer>::ofError(badRequest(billing_api::WithdrawalErrorCode::WithdrawalInsufficientData, "invalid risk manager action"));
}

} // namespace billing::withdrawals
